#include "scan_screen.h"

#include "asset_manager.h"
#include "bindings.h"

#include <algorithm>
#include <cstdio>

namespace screen {

ScanScreen::ScanScreen(viewmodel::BaseViewModel& view_model, app::AssetManager& assets)
    : BaseScreen(view_model, assets) {
    init();
}

ScanScreen::~ScanScreen() {
    lv_async_call_cancel(deliver_qr_async, this);
    stop_preview();
}

void ScanScreen::stop_preview() {
    if (timer_) {
        lv_timer_delete(timer_);
        timer_ = nullptr;
    }
    preview_.stop();
}

void ScanScreen::build_content(lv_obj_t* content) {
    auto* status_chip = lv_obj_create(content);
    lv_obj_remove_style_all(status_chip);
    lv_obj_set_size(status_chip, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_align(status_chip, LV_ALIGN_TOP_MID, 0, 4);
    lv_obj_set_style_radius(status_chip, 8, 0);
    lv_obj_clear_flag(status_chip, LV_OBJ_FLAG_SCROLLABLE);
    reactive::bind_theme(status_chip, view_model().dark_mode_subject(), reactive::ThemeRole::Button);

    status_label_ = lv_label_create(status_chip);
    lv_label_bind_text(status_label_, view_model().scan_status_subject(), nullptr);
    auto* status_font = assets().load_standard_font(12, app::StandardFontWeight::Regular);
    lv_obj_set_style_text_font(status_label_, status_font ? status_font : &lv_font_montserrat_12, 0);
    lv_label_set_long_mode(status_label_, LV_LABEL_LONG_DOT);
    lv_obj_set_style_max_width(status_label_, 280, 0);
    reactive::bind_theme(status_label_, view_model().dark_mode_subject(), reactive::ThemeRole::Text);

    image_ = lv_image_create(content);
    lv_obj_set_size(image_, 320, 110);
    lv_obj_align(image_, LV_ALIGN_BOTTOM_MID, 0, 0);

    platform::camera::CameraInfo camera;
    std::string error;
    if (!platform::camera::find_mipi_csi_camera(camera, error) || !preview_.start(camera, error)) {
        const char* message = error.empty() ? "Camera unavailable" : error.c_str();
        lv_label_set_text(status_label_, message);
        lv_obj_add_flag(image_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_move_foreground(status_chip);
        std::fprintf(stderr, "[fido-bt] camera start failed: %s\n", message);
        return;
    }

    view_model().scan_status_subject(); // keep subject alive
    lv_obj_move_foreground(status_chip);
    timer_ = lv_timer_create(timer_cb, 33, this);
}

void ScanScreen::timer_cb(lv_timer_t* timer) {
    auto* self = static_cast<ScanScreen*>(lv_timer_get_user_data(timer));
    if (self) {
        self->on_timer();
    }
}

void ScanScreen::deliver_qr_async(void* user_data) {
    auto* self = static_cast<ScanScreen*>(user_data);
    if (!self) {
        return;
    }
    self->qr_delivery_scheduled_ = false;
    if (!self->pending_uri_.empty()) {
        const std::string uri = self->pending_uri_;
        self->pending_uri_.clear();
        // Navigate only after the scan timer has been stopped so ScreenManager
        // can destroy this page safely.
        self->view_model().on_qr_uri(uri);
    }
}

void ScanScreen::on_timer() {
    if (qr_delivery_scheduled_) {
        return;
    }

    int width = 0;
    int height = 0;
    if (!preview_.copy_frame_rgb565(frame_, width, height) || frame_.empty() || !image_) {
        return;
    }

    // Camera already delivers a 320x110 RGB565 preview.
    constexpr int kPrevW = 320;
    constexpr int kPrevH = 110;
    if (width == kPrevW && height == kPrevH) {
        preview_frame_.swap(frame_);
    } else {
        preview_frame_.assign(static_cast<size_t>(kPrevW) * static_cast<size_t>(kPrevH), 0);
        for (int y = 0; y < kPrevH; ++y) {
            const int src_y = (y * height) / kPrevH;
            for (int x = 0; x < kPrevW; ++x) {
                const int src_x = (x * width) / kPrevW;
                preview_frame_[static_cast<size_t>(y) * kPrevW + static_cast<size_t>(x)] =
                    frame_[static_cast<size_t>(src_y) * static_cast<size_t>(width) +
                           static_cast<size_t>(src_x)];
            }
        }
    }

    image_dsc_.header.magic = LV_IMAGE_HEADER_MAGIC;
    image_dsc_.header.cf = LV_COLOR_FORMAT_RGB565;
    image_dsc_.header.flags = 0;
    image_dsc_.header.w = kPrevW;
    image_dsc_.header.h = kPrevH;
    image_dsc_.header.stride = kPrevW * 2;
    image_dsc_.data_size = preview_frame_.size() * sizeof(uint16_t);
    image_dsc_.data = reinterpret_cast<const uint8_t*>(preview_frame_.data());
    lv_image_set_src(image_, &image_dsc_);

    std::string uri;
    if (!preview_.take_decoded_qr(uri)) {
        return;
    }

    pending_uri_ = std::move(uri);
    stop_preview();
    qr_delivery_scheduled_ = true;
    if (lv_async_call(deliver_qr_async, this) != LV_RESULT_OK) {
        qr_delivery_scheduled_ = false;
        view_model().on_qr_uri(pending_uri_);
        pending_uri_.clear();
    }
}

} // namespace screen
