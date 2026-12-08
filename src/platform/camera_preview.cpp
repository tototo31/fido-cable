#include "camera_preview.h"

#include "qr_decode.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <span>
#include <thread>
#include <unordered_map>
#include <vector>

#if !USE_DESKTOP
#include <libcamera/camera.h>
#include <libcamera/camera_manager.h>
#include <libcamera/control_ids.h>
#include <libcamera/controls.h>
#include <libcamera/framebuffer_allocator.h>
#include <libcamera/formats.h>
#include <libcamera/request.h>
#include <libcamera/stream.h>

#include <sys/mman.h>
#include <unistd.h>
#endif

namespace platform::camera {
namespace {

constexpr int kPreviewW = 320;
constexpr int kPreviewH = 110;

uint16_t gray_to_rgb565(uint8_t y) {
    return static_cast<uint16_t>(((y & 0xF8) << 8) | ((y & 0xFC) << 3) | (y >> 3));
}

} // namespace

struct PreviewSession::Impl {
    bool running{false};
    bool mock{false};
    int width{1280};
    int height{720};
    mutable int mock_frame{0};
    mutable bool qr_emitted{false};
    mutable std::string pending_qr;
    mutable std::mutex frame_mutex;
    // Display buffer is always preview-sized; gray stays full-res for decode.
    mutable std::vector<uint16_t> latest_preview;
    mutable std::vector<uint8_t> latest_gray;
    mutable std::atomic<bool> frame_ready{false};
    mutable int decode_counter{0};
    mutable std::atomic<bool> decode_busy{false};
    mutable std::thread decode_thread;

    // Capture → process handoff (never block the libcamera completion path).
    mutable std::mutex capture_mutex;
    mutable std::condition_variable capture_cv;
    mutable std::vector<uint8_t> raw_y; // tightly packed Y, sensor orientation
    mutable int raw_stride{0};
    mutable uint64_t raw_seq{0};
    mutable uint64_t processed_seq{0};
    mutable std::thread process_thread;
    mutable std::atomic<bool> process_stop{false};

#if !USE_DESKTOP
    std::unique_ptr<libcamera::CameraManager> cm;
    std::shared_ptr<libcamera::Camera> camera;
    std::unique_ptr<libcamera::CameraConfiguration> config;
    std::unique_ptr<libcamera::FrameBufferAllocator> allocator;
    libcamera::Stream* stream{nullptr};
    libcamera::PixelFormat stream_format{libcamera::formats::YUV420};
    int stream_stride{0};
    std::vector<std::unique_ptr<libcamera::Request>> requests;
    struct MappedBuffer {
        void* addr{nullptr};
        size_t size{0};
    };
    std::unordered_map<const libcamera::FrameBuffer*, MappedBuffer> mapped;

    void request_complete(libcamera::Request* request);
    bool open_libcamera(std::string& error);
    void close_libcamera();
    void ingest_y_plane(const uint8_t* src, size_t bytes_used);
#endif

    void start_process_thread();
    void stop_process_thread();
    void process_loop() const;
    void build_preview_from_gray(const std::vector<uint8_t>& gray,
                                 std::vector<uint16_t>& preview) const;
    void maybe_decode_qr() const;
    void decode_worker(std::vector<uint8_t> gray, int w, int h, int phase) const;
};

void PreviewSession::Impl::build_preview_from_gray(const std::vector<uint8_t>& gray,
                                                   std::vector<uint16_t>& preview) const {
    preview.resize(static_cast<size_t>(kPreviewW) * static_cast<size_t>(kPreviewH));
    for (int y = 0; y < kPreviewH; ++y) {
        const int src_y = (y * height) / kPreviewH;
        const uint8_t* row = gray.data() + static_cast<size_t>(src_y) * static_cast<size_t>(width);
        uint16_t* out = preview.data() + static_cast<size_t>(y) * static_cast<size_t>(kPreviewW);
        for (int x = 0; x < kPreviewW; ++x) {
            const int src_x = (x * width) / kPreviewW;
            out[x] = gray_to_rgb565(row[src_x]);
        }
    }
}

void PreviewSession::Impl::start_process_thread() {
    stop_process_thread();
    process_stop = false;
    process_thread = std::thread(&PreviewSession::Impl::process_loop, this);
}

void PreviewSession::Impl::stop_process_thread() {
    process_stop = true;
    capture_cv.notify_all();
    if (process_thread.joinable()) {
        process_thread.join();
    }
}

void PreviewSession::Impl::process_loop() const {
    std::vector<uint8_t> local_raw;
    std::vector<uint8_t> rotated;
    std::vector<uint16_t> preview;
    int local_w = 0;
    int local_h = 0;
    int local_stride = 0;

    while (!process_stop.load()) {
        {
            std::unique_lock lock(capture_mutex);
            capture_cv.wait(lock, [&] {
                return process_stop.load() || raw_seq != processed_seq;
            });
            if (process_stop.load()) {
                break;
            }
            // Drop to newest frame if the worker fell behind.
            local_raw = raw_y;
            local_w = width;
            local_h = height;
            local_stride = raw_stride > 0 ? raw_stride : width;
            processed_seq = raw_seq;
        }

        if (local_raw.empty() || local_w <= 0 || local_h <= 0) {
            continue;
        }

        rotated.resize(static_cast<size_t>(local_w) * static_cast<size_t>(local_h));
        // 180° rotate (IMX219 is upside-down on Cardputer).
        for (int y = 0; y < local_h; ++y) {
            const uint8_t* row =
                local_raw.data() + static_cast<size_t>(y) * static_cast<size_t>(local_stride);
            uint8_t* dst =
                rotated.data() + static_cast<size_t>(local_h - 1 - y) * static_cast<size_t>(local_w);
            for (int x = 0; x < local_w; ++x) {
                dst[local_w - 1 - x] = row[x];
            }
        }

        build_preview_from_gray(rotated, preview);
        {
            std::lock_guard lock(frame_mutex);
            latest_gray.swap(rotated);
            latest_preview.swap(preview);
            frame_ready = true;
        }
        maybe_decode_qr();
    }
}

#if !USE_DESKTOP
void PreviewSession::Impl::close_libcamera() {
    if (camera) {
        camera->requestCompleted.disconnect(this);
        camera->stop();
    }
    requests.clear();
    for (auto& entry : mapped) {
        if (entry.second.addr && entry.second.addr != MAP_FAILED) {
            munmap(entry.second.addr, entry.second.size);
        }
    }
    mapped.clear();
    allocator.reset();
    if (camera) {
        camera->release();
        camera.reset();
    }
    if (cm) {
        cm->stop();
        cm.reset();
    }
    stream = nullptr;
}

bool PreviewSession::Impl::open_libcamera(std::string& error) {
    cm = std::make_unique<libcamera::CameraManager>();
    if (cm->start()) {
        error = "CameraManager start failed";
        return false;
    }

    std::shared_ptr<libcamera::Camera> selected;
    for (const auto& cam : cm->cameras()) {
        std::string lower = cam->id();
        std::transform(lower.begin(), lower.end(), lower.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (lower.find("imx219") != std::string::npos) {
            selected = cam;
            break;
        }
        if (!selected) {
            selected = cam;
        }
    }
    if (!selected) {
        error = "No IMX219 camera";
        close_libcamera();
        return false;
    }

    camera = selected;
    if (camera->acquire()) {
        error = "Camera acquire failed";
        close_libcamera();
        return false;
    }

    // Prefer 1080p for phone OLED module detail; keep bufferCount low so the
    // CSI/ISP pipeline stays live on Cardputer RAM.
    const std::pair<unsigned, unsigned> sizes[] = {
        {1920u, 1080u}, {1280u, 720u}, {1640u, 1232u}, {640u, 480u}};
    bool configured = false;
    for (const auto& sz : sizes) {
        config = camera->generateConfiguration({libcamera::StreamRole::Viewfinder});
        if (!config || config->empty()) {
            continue;
        }
        auto& try_cfg = config->at(0);
        try_cfg.size.width = sz.first;
        try_cfg.size.height = sz.second;
        try_cfg.pixelFormat = libcamera::formats::YUV420;
        try_cfg.bufferCount = 3;
        if (config->validate() == libcamera::CameraConfiguration::Invalid) {
            continue;
        }
        if (camera->configure(config.get()) == 0) {
            configured = true;
            break;
        }
    }
    if (!configured || !config || config->empty()) {
        error = "Camera configure failed";
        close_libcamera();
        return false;
    }

    auto& cfg = config->at(0);
    stream = cfg.stream();
    width = static_cast<int>(cfg.size.width);
    height = static_cast<int>(cfg.size.height);
    stream_stride = cfg.stride;
    stream_format = cfg.pixelFormat;
    latest_preview.assign(static_cast<size_t>(kPreviewW) * static_cast<size_t>(kPreviewH), 0);
    latest_gray.assign(static_cast<size_t>(width) * static_cast<size_t>(height), 0);
    {
        std::lock_guard lock(capture_mutex);
        raw_y.assign(static_cast<size_t>(width) * static_cast<size_t>(height), 0);
        raw_stride = width;
        raw_seq = 0;
        processed_seq = 0;
    }

    std::fprintf(stderr,
                 "[fido-bt] IMX219 stream %dx%d stride=%d format=%s\n",
                 width,
                 height,
                 stream_stride,
                 cfg.pixelFormat.toString().c_str());

    allocator = std::make_unique<libcamera::FrameBufferAllocator>(camera);
    if (allocator->allocate(stream) < 0) {
        error = "FrameBuffer allocate failed";
        close_libcamera();
        return false;
    }

    for (const auto& buffer : allocator->buffers(stream)) {
        if (buffer->planes().empty()) {
            continue;
        }
        const auto& plane = buffer->planes()[0];
        void* memory = mmap(nullptr,
                            plane.length,
                            PROT_READ | PROT_WRITE,
                            MAP_SHARED,
                            plane.fd.get(),
                            plane.offset);
        if (memory == MAP_FAILED) {
            continue;
        }
        MappedBuffer mapped_buf;
        mapped_buf.addr = memory;
        mapped_buf.size = plane.length;
        mapped[buffer.get()] = mapped_buf;
        auto request = camera->createRequest();
        if (!request || request->addBuffer(stream, buffer.get()) < 0) {
            continue;
        }
        requests.push_back(std::move(request));
    }
    if (requests.empty()) {
        error = "No camera requests";
        close_libcamera();
        return false;
    }

    camera->requestCompleted.connect(this, &PreviewSession::Impl::request_complete);

    // Phone OLED: bright self-lit screens blow out with EV+. Use short AE,
    // centre meter, highlight constraint, and negative EV so black modules
    // keep contrast (prior +0.75 EV crops were mean~243 / min~109).
    libcamera::ControlList start_controls(camera->controls());
    start_controls.set(libcamera::controls::AeEnable, true);
    start_controls.set(libcamera::controls::AeExposureMode,
                       libcamera::controls::AeExposureModeShort);
    start_controls.set(libcamera::controls::AeMeteringMode,
                       libcamera::controls::AeMeteringModeCentreWeighted);
    start_controls.set(libcamera::controls::AeConstraintMode,
                       libcamera::controls::AeConstraintModeHighlight);
    start_controls.set(libcamera::controls::ExposureValue, -0.75f);
    start_controls.set(libcamera::controls::Brightness, -0.05f);
    start_controls.set(libcamera::controls::Contrast, 1.4f);
    start_controls.set(libcamera::controls::Sharpness, 2.0f);
    const std::array<int64_t, 2> frame_limits{33333, 33333};
    start_controls.set(libcamera::controls::FrameDurationLimits,
                       std::span<const int64_t, 2>{frame_limits});

    if (camera->start(&start_controls)) {
        std::fprintf(stderr, "[fido-bt] camera start with AE controls failed; retrying plain\n");
        if (camera->start()) {
            error = "Camera start failed";
            close_libcamera();
            return false;
        }
    }
    for (auto& request : requests) {
        camera->queueRequest(request.get());
    }
    return true;
}

void PreviewSession::Impl::ingest_y_plane(const uint8_t* src, size_t bytes_used) {
    const int y_stride = stream_stride > 0 ? stream_stride : width;
    if (bytes_used < static_cast<size_t>(y_stride) * static_cast<size_t>(height)) {
        return;
    }

    std::lock_guard lock(capture_mutex);
    raw_y.resize(static_cast<size_t>(width) * static_cast<size_t>(height));
    raw_stride = width;
    // Tight-pack Y only — no rotate/preview on the camera thread.
    for (int y = 0; y < height; ++y) {
        std::memcpy(raw_y.data() + static_cast<size_t>(y) * static_cast<size_t>(width),
                    src + static_cast<size_t>(y) * static_cast<size_t>(y_stride),
                    static_cast<size_t>(width));
    }
    ++raw_seq;
    capture_cv.notify_one();
}

void PreviewSession::Impl::request_complete(libcamera::Request* request) {
    if (!request || request->status() == libcamera::Request::RequestCancelled) {
        return;
    }
    auto it = request->buffers().find(stream);
    if (it != request->buffers().end()) {
        auto map_it = mapped.find(it->second);
        if (map_it != mapped.end()) {
            ingest_y_plane(reinterpret_cast<const uint8_t*>(map_it->second.addr),
                           map_it->second.size);
        }
    }
    // Requeue immediately so the sensor pipeline never waits on decode/UI work.
    request->reuse(libcamera::Request::ReuseBuffers);
    if (camera && running) {
        camera->queueRequest(request);
    }
}
#endif

void PreviewSession::Impl::decode_worker(std::vector<uint8_t> gray, int w, int h, int phase) const {
    // Phone-first ladder: centre crops + phone preprocess, then light full-frame.
    std::string text;

    auto make_crop = [&](int num, int den, std::vector<uint8_t>& crop, int& crop_w, int& crop_h) {
        crop_w = (w * num) / den;
        crop_h = (h * num) / den;
        if (crop_w < 80 || crop_h < 80 || crop_w > w || crop_h > h) {
            return false;
        }
        const int x0 = (w - crop_w) / 2;
        const int y0 = (h - crop_h) / 2;
        crop.resize(static_cast<size_t>(crop_w) * static_cast<size_t>(crop_h));
        for (int y = 0; y < crop_h; ++y) {
            std::memcpy(crop.data() + static_cast<size_t>(y) * static_cast<size_t>(crop_w),
                        gray.data() + static_cast<size_t>(y0 + y) * static_cast<size_t>(w) +
                            static_cast<size_t>(x0),
                        static_cast<size_t>(crop_w));
        }
        return true;
    };

    if (w >= 480 && h >= 360) {
        const int ratios[][2] = {{3, 4}, {5, 6}, {2, 3}, {9, 10}};
        const int primary = ratios[phase % 4][0];
        const int primary_den = ratios[phase % 4][1];
        std::vector<uint8_t> crop;
        int crop_w = 0;
        int crop_h = 0;
        if (make_crop(primary, primary_den, crop, crop_w, crop_h)) {
            text = qr::decode_gray_phone(crop.data(), crop_w, crop_h, crop_w);
            if (text.empty()) {
                text = qr::decode_gray_fast(crop.data(), crop_w, crop_h, crop_w);
            }
        }
        if (text.empty()) {
            for (const auto& ratio : ratios) {
                if (ratio[0] == primary && ratio[1] == primary_den) {
                    continue;
                }
                if (!make_crop(ratio[0], ratio[1], crop, crop_w, crop_h)) {
                    continue;
                }
                text = qr::decode_gray_fast(crop.data(), crop_w, crop_h, crop_w);
                if (!text.empty()) {
                    break;
                }
                text = qr::decode_gray_phone(crop.data(), crop_w, crop_h, crop_w);
                if (!text.empty()) {
                    break;
                }
            }
        }
    }
    if (text.empty()) {
        text = qr::decode_gray_fast(gray.data(), w, h, w);
    }
    if (text.empty() && w >= 960 && h >= 540) {
        const int dw = w / 2;
        const int dh = h / 2;
        std::vector<uint8_t> small(static_cast<size_t>(dw) * static_cast<size_t>(dh));
        for (int y = 0; y < dh; ++y) {
            const uint8_t* src = gray.data() + static_cast<size_t>(y * 2) * static_cast<size_t>(w);
            uint8_t* dst = small.data() + static_cast<size_t>(y) * static_cast<size_t>(dw);
            for (int x = 0; x < dw; ++x) {
                dst[x] = src[x * 2];
            }
        }
        text = qr::decode_gray_phone(small.data(), dw, dh, dw);
        if (text.empty()) {
            text = qr::decode_gray_fast(small.data(), dw, dh, dw);
        }
    }
    if (text.empty()) {
        text = qr::decode_gray(gray.data(), w, h, w);
    }

    if (!text.empty()) {
        std::string upper = text;
        std::transform(upper.begin(), upper.end(), upper.begin(),
                       [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
        if (upper.rfind("FIDO:/", 0) == 0) {
            std::fprintf(stderr, "[fido-bt] decoded FIDO QR (%zu bytes)\n", text.size());
            pending_qr = text;
            qr_emitted = true;
        } else {
            std::fprintf(stderr, "[fido-bt] ignoring non-FIDO QR (%zu bytes)\n", text.size());
        }
    } else if ((phase % 30) == 0 && w > 0 && h > 0) {
        // Periodic exposure diagnostic for phone-OLED tuning.
        const int cw = w / 2;
        const int ch = h / 2;
        const int x0 = (w - cw) / 2;
        const int y0 = (h - ch) / 2;
        uint64_t sum = 0;
        uint8_t lo = 255;
        uint8_t hi = 0;
        for (int y = 0; y < ch; ++y) {
            const uint8_t* row =
                gray.data() + static_cast<size_t>(y0 + y) * static_cast<size_t>(w) +
                static_cast<size_t>(x0);
            for (int x = 0; x < cw; ++x) {
                const uint8_t px = row[x];
                sum += px;
                lo = std::min(lo, px);
                hi = std::max(hi, px);
            }
        }
        const double mean =
            static_cast<double>(sum) / static_cast<double>(std::max(1, cw * ch));
        std::fprintf(stderr,
                     "[fido-bt] QR miss %dx%d centre mean=%.1f min=%u max=%u\n",
                     w,
                     h,
                     mean,
                     lo,
                     hi);
    }
    decode_busy = false;
}

void PreviewSession::Impl::maybe_decode_qr() const {
    if (qr_emitted || decode_busy.load()) {
        return;
    }
    // Every 3rd processed frame — leaves headroom for live preview FPS.
    const int phase = ++decode_counter;
    if ((phase % 3) != 0) {
        return;
    }

    std::vector<uint8_t> gray_copy;
    int w = 0;
    int h = 0;
    {
        std::lock_guard lock(frame_mutex);
        if (latest_gray.empty()) {
            return;
        }
        gray_copy = latest_gray;
        w = width;
        h = height;
    }

    bool expected = false;
    if (!decode_busy.compare_exchange_strong(expected, true)) {
        return;
    }
    if (decode_thread.joinable()) {
        decode_thread.join();
    }
    decode_thread =
        std::thread(&PreviewSession::Impl::decode_worker, this, std::move(gray_copy), w, h, phase);
}

PreviewSession::PreviewSession() : impl_(std::make_unique<Impl>()) {}

PreviewSession::~PreviewSession() {
    stop();
}

bool find_mipi_csi_camera(CameraInfo& camera, std::string& error) {
    camera = {};
    camera.width = 1280;
    camera.height = 720;
#if USE_DESKTOP
    camera.name = "mock-camera";
    camera.mock = true;
#else
    camera.name = "imx219";
    camera.mock = false;
#endif
    error.clear();
    return true;
}

bool PreviewSession::start(const CameraInfo& camera, std::string& error) {
    stop();
    impl_->width = camera.width > 0 ? camera.width : 1280;
    impl_->height = camera.height > 0 ? camera.height : 720;
    impl_->mock = camera.mock;
    impl_->mock_frame = 0;
    impl_->qr_emitted = false;
    impl_->pending_qr.clear();
    impl_->decode_counter = 0;
    impl_->decode_busy = false;
    impl_->latest_preview.assign(static_cast<size_t>(kPreviewW) * static_cast<size_t>(kPreviewH),
                                  0x2104);
    impl_->latest_gray.assign(static_cast<size_t>(impl_->width) * static_cast<size_t>(impl_->height),
                               0);
    impl_->frame_ready = false;
    {
        std::lock_guard lock(impl_->capture_mutex);
        impl_->raw_y.assign(static_cast<size_t>(impl_->width) * static_cast<size_t>(impl_->height),
                            0);
        impl_->raw_stride = impl_->width;
        impl_->raw_seq = 0;
        impl_->processed_seq = 0;
    }

#if USE_DESKTOP
    (void)error;
    impl_->running = true;
    return true;
#else
    if (impl_->mock) {
        impl_->running = true;
        return true;
    }
    impl_->start_process_thread();
    if (!impl_->open_libcamera(error)) {
        impl_->stop_process_thread();
        impl_->running = false;
        return false;
    }
    impl_->running = true;
    return true;
#endif
}

bool PreviewSession::running() const {
    return impl_ && impl_->running;
}

bool PreviewSession::copy_frame_rgb565(std::vector<uint16_t>& frame, int& width, int& height) const {
    if (!impl_ || !impl_->running) {
        return false;
    }

#if USE_DESKTOP
    width = kPreviewW;
    height = kPreviewH;
    frame.assign(static_cast<size_t>(width) * static_cast<size_t>(height), 0x2104);
    ++impl_->mock_frame;
    const int bar_x = (impl_->mock_frame / 2) % width;
    for (int y = height / 3; y < (height * 2) / 3; ++y) {
        for (int x = 0; x < 12; ++x) {
            const int px = (bar_x + x) % width;
            frame[static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(px)] =
                0xFFFF;
        }
    }
    if (!impl_->qr_emitted && impl_->mock_frame > 45) {
        impl_->pending_qr = "MOCK_READY";
        impl_->qr_emitted = true;
    }
    return true;
#else
    std::lock_guard lock(impl_->frame_mutex);
    width = kPreviewW;
    height = kPreviewH;
    if (!impl_->frame_ready || impl_->latest_preview.empty()) {
        frame.assign(static_cast<size_t>(width) * static_cast<size_t>(height), 0);
        return true;
    }
    frame = impl_->latest_preview;
    return true;
#endif
}

bool PreviewSession::take_decoded_qr(std::string& uri) {
    if (!impl_ || !impl_->running || impl_->pending_qr.empty()) {
        return false;
    }
    uri = impl_->pending_qr;
    impl_->pending_qr.clear();
    return true;
}

void PreviewSession::stop() {
    if (!impl_) {
        return;
    }
    impl_->running = false;
#if !USE_DESKTOP
    impl_->close_libcamera();
    impl_->stop_process_thread();
#endif
    if (impl_->decode_thread.joinable()) {
        impl_->decode_thread.join();
    }
    impl_->decode_busy = false;
    impl_->mock = false;
    impl_->qr_emitted = false;
    impl_->pending_qr.clear();
    impl_->frame_ready = false;
}

} // namespace platform::camera
