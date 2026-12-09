#include "qr_decode.h"

extern "C" {
#include "quirc.h"
}

// zbar.h injects C++ wrappers under __cplusplus; those break aarch64 g++ 14.
// Force the pure C API only.
#pragma push_macro("__cplusplus")
#undef __cplusplus
extern "C" {
#include <zbar.h>
}
#pragma pop_macro("__cplusplus")

#include <algorithm>
#include <cstring>
#include <vector>

namespace platform::qr {
namespace {

uint8_t luminance_rgb565(uint16_t pixel) {
    const unsigned r = (pixel >> 11) & 0x1F;
    const unsigned g = (pixel >> 5) & 0x3F;
    const unsigned b = pixel & 0x1F;
    const unsigned r8 = (r << 3) | (r >> 2);
    const unsigned g8 = (g << 2) | (g >> 4);
    const unsigned b8 = (b << 3) | (b >> 2);
    return static_cast<uint8_t>((r8 * 77 + g8 * 150 + b8 * 29) >> 8);
}

void stretch_contrast(uint8_t* gray, size_t n) {
    uint8_t lo = 255;
    uint8_t hi = 0;
    for (size_t i = 0; i < n; ++i) {
        lo = std::min(lo, gray[i]);
        hi = std::max(hi, gray[i]);
    }
    if (hi <= lo + 8) {
        return;
    }
    const int span = hi - lo;
    for (size_t i = 0; i < n; ++i) {
        gray[i] = static_cast<uint8_t>(((gray[i] - lo) * 255) / span);
    }
}

void box_blur_3x3(const uint8_t* src, uint8_t* dst, int w, int h) {
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            int sum = 0;
            int count = 0;
            for (int dy = -1; dy <= 1; ++dy) {
                const int yy = y + dy;
                if (yy < 0 || yy >= h) {
                    continue;
                }
                const uint8_t* row = src + static_cast<size_t>(yy) * static_cast<size_t>(w);
                for (int dx = -1; dx <= 1; ++dx) {
                    const int xx = x + dx;
                    if (xx < 0 || xx >= w) {
                        continue;
                    }
                    sum += row[xx];
                    ++count;
                }
            }
            dst[static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)] =
                static_cast<uint8_t>(sum / std::max(1, count));
        }
    }
}

void unsharp_mask(uint8_t* gray, int w, int h, int amount_q8) {
    std::vector<uint8_t> blur(static_cast<size_t>(w) * static_cast<size_t>(h));
    box_blur_3x3(gray, blur.data(), w, h);
    const size_t n = blur.size();
    for (size_t i = 0; i < n; ++i) {
        const int sharpened = gray[i] + ((amount_q8 * (gray[i] - blur[i])) / 256);
        gray[i] = static_cast<uint8_t>(std::clamp(sharpened, 0, 255));
    }
}

// Min-filter: expands dark QR modules that OLED bloom has thinned.
void erode_min_3x3(uint8_t* gray, int w, int h) {
    std::vector<uint8_t> copy(gray, gray + static_cast<size_t>(w) * static_cast<size_t>(h));
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            uint8_t m = 255;
            for (int dy = -1; dy <= 1; ++dy) {
                const int yy = y + dy;
                if (yy < 0 || yy >= h) {
                    continue;
                }
                const uint8_t* row = copy.data() + static_cast<size_t>(yy) * static_cast<size_t>(w);
                for (int dx = -1; dx <= 1; ++dx) {
                    const int xx = x + dx;
                    if (xx < 0 || xx >= w) {
                        continue;
                    }
                    m = std::min(m, row[xx]);
                }
            }
            gray[static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)] = m;
        }
    }
}

uint8_t mean_u8(const uint8_t* gray, size_t n) {
    if (n == 0) {
        return 0;
    }
    uint64_t sum = 0;
    for (size_t i = 0; i < n; ++i) {
        sum += gray[i];
    }
    return static_cast<uint8_t>(sum / n);
}

void adaptive_threshold_mean(const uint8_t* src,
                             uint8_t* dst,
                             int w,
                             int h,
                             int block,
                             int c) {
    if (block < 3) {
        block = 3;
    }
    if ((block % 2) == 0) {
        ++block;
    }
    const int radius = block / 2;
    std::vector<uint32_t> integral(static_cast<size_t>(w + 1) * static_cast<size_t>(h + 1), 0);
    for (int y = 0; y < h; ++y) {
        uint32_t row_sum = 0;
        for (int x = 0; x < w; ++x) {
            row_sum += src[static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)];
            const uint32_t above =
                integral[static_cast<size_t>(y) * static_cast<size_t>(w + 1) + static_cast<size_t>(x + 1)];
            integral[static_cast<size_t>(y + 1) * static_cast<size_t>(w + 1) +
                     static_cast<size_t>(x + 1)] = above + row_sum;
        }
    }

    auto rect_sum = [&](int x0, int y0, int x1, int y1) -> uint32_t {
        x0 = std::max(0, x0);
        y0 = std::max(0, y0);
        x1 = std::min(w, x1);
        y1 = std::min(h, y1);
        const auto at = [&](int x, int y) {
            return integral[static_cast<size_t>(y) * static_cast<size_t>(w + 1) + static_cast<size_t>(x)];
        };
        return at(x1, y1) - at(x0, y1) - at(x1, y0) + at(x0, y0);
    };

    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const int x0 = x - radius;
            const int y0 = y - radius;
            const int x1 = x + radius + 1;
            const int y1 = y + radius + 1;
            const int bw = std::min(w, x1) - std::max(0, x0);
            const int bh = std::min(h, y1) - std::max(0, y0);
            const int area = std::max(1, bw * bh);
            const int mean = static_cast<int>(rect_sum(x0, y0, x1, y1) / static_cast<uint32_t>(area));
            const int px = src[static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)];
            dst[static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)] =
                (px <= (mean - c)) ? 0 : 255;
        }
    }
}

std::string decode_zbar(const uint8_t* gray, int width, int height, int stride, int density) {
    zbar_image_scanner_t* scanner = zbar_image_scanner_create();
    if (!scanner) {
        return {};
    }
    zbar_image_scanner_set_config(scanner, ZBAR_NONE, ZBAR_CFG_ENABLE, 0);
    zbar_image_scanner_set_config(scanner, ZBAR_QRCODE, ZBAR_CFG_ENABLE, 1);
    zbar_image_scanner_set_config(scanner, ZBAR_QRCODE, ZBAR_CFG_X_DENSITY, density);
    zbar_image_scanner_set_config(scanner, ZBAR_QRCODE, ZBAR_CFG_Y_DENSITY, density);

    // ZBar wants tightly packed Y800; copy if stride != width.
    std::vector<uint8_t> packed;
    const uint8_t* data = gray;
    size_t data_len = static_cast<size_t>(width) * static_cast<size_t>(height);
    if (stride != width) {
        packed.resize(data_len);
        for (int y = 0; y < height; ++y) {
            std::memcpy(packed.data() + static_cast<size_t>(y) * static_cast<size_t>(width),
                        gray + static_cast<size_t>(y) * static_cast<size_t>(stride),
                        static_cast<size_t>(width));
        }
        data = packed.data();
    }

    zbar_image_t* image = zbar_image_create();
    zbar_image_set_format(image, zbar_fourcc('Y', '8', '0', '0'));
    zbar_image_set_size(image, static_cast<unsigned>(width), static_cast<unsigned>(height));
    zbar_image_set_data(image, data, data_len, nullptr);

    std::string result;
    if (zbar_scan_image(scanner, image) > 0) {
        const zbar_symbol_t* sym = zbar_image_first_symbol(image);
        for (; sym; sym = zbar_symbol_next(sym)) {
            if (zbar_symbol_get_type(sym) != ZBAR_QRCODE) {
                continue;
            }
            const char* data_ptr = zbar_symbol_get_data(sym);
            const int data_len_sym = zbar_symbol_get_data_length(sym);
            if (data_ptr && data_len_sym > 0) {
                result.assign(data_ptr, static_cast<size_t>(data_len_sym));
                break;
            }
        }
    }

    zbar_image_destroy(image);
    zbar_image_scanner_destroy(scanner);
    return result;
}

std::string decode_quirc(const uint8_t* gray, int width, int height, int stride) {
    quirc* qr = quirc_new();
    if (!qr) {
        return {};
    }
    if (quirc_resize(qr, width, height) < 0) {
        quirc_destroy(qr);
        return {};
    }

    int w = 0;
    int h = 0;
    uint8_t* dst = quirc_begin(qr, &w, &h);
    if (!dst || w != width || h != height) {
        quirc_destroy(qr);
        return {};
    }
    for (int y = 0; y < height; ++y) {
        std::memcpy(dst + static_cast<size_t>(y) * static_cast<size_t>(width),
                    gray + static_cast<size_t>(y) * static_cast<size_t>(stride),
                    static_cast<size_t>(width));
    }
    quirc_end(qr);

    std::string result;
    const int count = quirc_count(qr);
    for (int i = 0; i < count; ++i) {
        quirc_code code{};
        quirc_data data{};
        quirc_extract(qr, i, &code);
        quirc_decode_error_t err = quirc_decode(&code, &data);
        if (err == QUIRC_ERROR_DATA_ECC) {
            quirc_flip(&code);
            err = quirc_decode(&code, &data);
        }
        if (err != QUIRC_SUCCESS) {
            continue;
        }
        result.assign(reinterpret_cast<const char*>(data.payload),
                      static_cast<size_t>(data.payload_len));
        break;
    }
    quirc_destroy(qr);
    return result;
}

std::string decode_pair(const uint8_t* gray, int width, int height, int stride, int density) {
    auto text = decode_zbar(gray, width, height, stride, density);
    if (!text.empty()) {
        return text;
    }
    return decode_quirc(gray, width, height, stride);
}

std::string decode_gray_passes(const uint8_t* gray, int width, int height, int stride) {
    auto text = decode_pair(gray, width, height, stride, 1);
    if (!text.empty()) {
        return text;
    }

    std::vector<uint8_t> copy(static_cast<size_t>(width) * static_cast<size_t>(height));
    for (int y = 0; y < height; ++y) {
        std::memcpy(copy.data() + static_cast<size_t>(y) * static_cast<size_t>(width),
                    gray + static_cast<size_t>(y) * static_cast<size_t>(stride),
                    static_cast<size_t>(width));
    }
    stretch_contrast(copy.data(), copy.size());
    text = decode_pair(copy.data(), width, height, width, 1);
    if (!text.empty()) {
        return text;
    }
    for (auto& px : copy) {
        px = static_cast<uint8_t>(255 - px);
    }
    return decode_pair(copy.data(), width, height, width, 1);
}

void copy_scaled(const uint8_t* gray,
                 int width,
                 int height,
                 int stride,
                 int dw,
                 int dh,
                 std::vector<uint8_t>& out) {
    out.resize(static_cast<size_t>(dw) * static_cast<size_t>(dh));
    for (int y = 0; y < dh; ++y) {
        const int src_y = (y * height) / dh;
        const uint8_t* src = gray + static_cast<size_t>(src_y) * static_cast<size_t>(stride);
        uint8_t* dst = out.data() + static_cast<size_t>(y) * static_cast<size_t>(dw);
        for (int x = 0; x < dw; ++x) {
            const int src_x = (x * width) / dw;
            dst[x] = src[src_x];
        }
    }
}

} // namespace

std::string decode_gray_fast(const uint8_t* gray, int width, int height, int stride) {
    if (!gray || width <= 0 || height <= 0 || stride < width) {
        return {};
    }
    return decode_zbar(gray, width, height, stride, 2);
}

std::string decode_gray(const uint8_t* gray, int width, int height, int stride) {
    if (!gray || width <= 0 || height <= 0 || stride < width) {
        return {};
    }
    return decode_gray_passes(gray, width, height, stride);
}

std::string decode_gray_phone(const uint8_t* gray, int width, int height, int stride) {
    if (!gray || width <= 0 || height <= 0 || stride < width) {
        return {};
    }

    // Keep module detail for dense FIDO payloads; only downscale if huge.
    constexpr int kMaxW = 960;
    std::vector<uint8_t> work;
    int w = width;
    int h = height;
    if (width > kMaxW) {
        const int dw = kMaxW;
        const int dh = std::max(1, (height * dw) / width);
        copy_scaled(gray, width, height, stride, dw, dh, work);
        w = dw;
        h = dh;
    } else {
        work.resize(static_cast<size_t>(width) * static_cast<size_t>(height));
        for (int y = 0; y < height; ++y) {
            std::memcpy(work.data() + static_cast<size_t>(y) * static_cast<size_t>(width),
                        gray + static_cast<size_t>(y) * static_cast<size_t>(stride),
                        static_cast<size_t>(width));
        }
    }

    const uint8_t mean = mean_u8(work.data(), work.size());
    // Blown / bloomed phone crops: thicken dark modules before stretch.
    if (mean >= 160) {
        erode_min_3x3(work.data(), w, h);
        if (mean >= 200) {
            erode_min_3x3(work.data(), w, h);
        }
    }

    stretch_contrast(work.data(), work.size());
    unsharp_mask(work.data(), w, h, mean >= 160 ? 400 : 320);

    auto text = decode_pair(work.data(), w, h, w, 1);
    if (!text.empty()) {
        return text;
    }

    std::vector<uint8_t> binary(work.size());
    int block = std::max(21, (std::min(w, h) / 4) | 1);
    if ((block % 2) == 0) {
        ++block;
    }
    const int thresh_c = mean >= 160 ? 6 : 3;
    adaptive_threshold_mean(work.data(), binary.data(), w, h, block, thresh_c);
    text = decode_pair(binary.data(), w, h, w, 1);
    if (!text.empty()) {
        return text;
    }

    for (auto& px : work) {
        px = static_cast<uint8_t>(255 - px);
    }
    text = decode_pair(work.data(), w, h, w, 1);
    if (!text.empty()) {
        return text;
    }
    adaptive_threshold_mean(work.data(), binary.data(), w, h, block, thresh_c);
    return decode_pair(binary.data(), w, h, w, 1);
}

std::string decode_rgb565(const uint16_t* pixels, int width, int height, int stride_pixels) {
    if (!pixels || width <= 0 || height <= 0 || stride_pixels < width) {
        return {};
    }
    std::vector<uint8_t> gray(static_cast<size_t>(width) * static_cast<size_t>(height));
    for (int y = 0; y < height; ++y) {
        const uint16_t* row = pixels + static_cast<size_t>(y) * static_cast<size_t>(stride_pixels);
        uint8_t* out = gray.data() + static_cast<size_t>(y) * static_cast<size_t>(width);
        for (int x = 0; x < width; ++x) {
            out[x] = luminance_rgb565(row[x]);
        }
    }
    return decode_gray(gray.data(), width, height, width);
}

} // namespace platform::qr
