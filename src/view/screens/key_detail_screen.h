#pragma once

#include "base_screen.h"

#include "lvgl.h"

namespace screen {

class KeyDetailScreen : public BaseScreen {
public:
    KeyDetailScreen(viewmodel::BaseViewModel& view_model, app::AssetManager& assets);

protected:
    void build_content(lv_obj_t* content) override;

private:
    static void scroll_changed_cb(lv_observer_t* observer, lv_subject_t* subject);
    static void detail_changed_cb(lv_observer_t* observer, lv_subject_t* subject);
    static void theme_changed_cb(lv_observer_t* observer, lv_subject_t* subject);
    static void status_changed_cb(lv_observer_t* observer, lv_subject_t* subject);
    static void pin_changed_cb(lv_observer_t* observer, lv_subject_t* subject);

    void rebuild_detail(bool reset_scroll);
    void paint_status();
    void paint_pin();

    lv_obj_t* scroll_{nullptr};
    lv_obj_t* status_chip_{nullptr};
    lv_obj_t* status_label_{nullptr};
    lv_obj_t* pin_card_{nullptr};
    lv_obj_t* pin_caption_{nullptr};
    lv_obj_t* pin_pips_[8]{};
    lv_obj_t* pin_count_{nullptr};
    const lv_font_t* name_font_{nullptr};
    const lv_font_t* body_font_{nullptr};
    const lv_font_t* header_font_{nullptr};
    const lv_font_t* status_font_{nullptr};
};

} // namespace screen
