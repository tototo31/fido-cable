#pragma once

#include "base_screen.h"
#include "camera_preview.h"

#include <string>
#include <vector>

namespace screen {

class ScanScreen : public BaseScreen {
public:
    ScanScreen(viewmodel::BaseViewModel& view_model, app::AssetManager& assets);
    ~ScanScreen() override;

protected:
    void build_content(lv_obj_t* content) override;

private:
    static void timer_cb(lv_timer_t* timer);
    static void deliver_qr_async(void* user_data);
    void on_timer();
    void stop_preview();

    platform::camera::PreviewSession preview_;
    lv_obj_t* image_{nullptr};
    lv_image_dsc_t image_dsc_{};
    std::vector<uint16_t> frame_;
    std::vector<uint16_t> preview_frame_;
    lv_timer_t* timer_{nullptr};
    lv_obj_t* status_label_{nullptr};
    std::string pending_uri_;
    bool qr_delivery_scheduled_{false};
};

} // namespace screen
