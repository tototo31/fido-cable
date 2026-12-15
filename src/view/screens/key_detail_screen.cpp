#include "key_detail_screen.h"

#include "asset_manager.h"
#include "bindings.h"

namespace screen {

KeyDetailScreen::KeyDetailScreen(viewmodel::BaseViewModel& view_model, app::AssetManager& assets)
    : BaseScreen(view_model, assets) {
    init();
}

void KeyDetailScreen::build_content(lv_obj_t* content) {
    scroll_ = lv_obj_create(content);
    lv_obj_remove_style_all(scroll_);
    lv_obj_set_size(scroll_, LV_PCT(100), LV_PCT(100));
    lv_obj_set_scroll_dir(scroll_, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(scroll_, LV_SCROLLBAR_MODE_AUTO);
    lv_obj_remove_flag(scroll_, LV_OBJ_FLAG_SCROLL_ELASTIC);
    lv_obj_set_flex_flow(scroll_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(scroll_, 4, 0);
    lv_obj_set_style_pad_left(scroll_, 8, 0);
    lv_obj_set_style_pad_right(scroll_, 12, 0);
    lv_obj_set_style_pad_top(scroll_, 4, 0);
    lv_obj_set_style_pad_bottom(scroll_, 4, 0);
    lv_obj_set_style_bg_opa(scroll_, LV_OPA_COVER, LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_color(scroll_, lv_color_hex(0x888888), LV_PART_SCROLLBAR);
    lv_obj_set_style_width(scroll_, 4, LV_PART_SCROLLBAR);
    lv_obj_set_style_radius(scroll_, 2, LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_opa(scroll_, LV_OPA_TRANSP, 0);

    auto* status = lv_label_create(scroll_);
    lv_label_bind_text(status, view_model().status_subject(), nullptr);
    auto* status_font = assets().load_standard_font(12, app::StandardFontWeight::Regular);
    lv_obj_set_style_text_font(status, status_font ? status_font : &lv_font_montserrat_12, 0);
    lv_label_set_long_mode(status, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(status, 292);
    reactive::bind_theme(status, view_model().dark_mode_subject(), reactive::ThemeRole::Text);

    auto* detail = lv_label_create(scroll_);
    lv_label_bind_text(detail, view_model().detail_subject(), nullptr);
    auto* font = assets().load_standard_font(11, app::StandardFontWeight::Regular);
    lv_obj_set_style_text_font(detail, font ? font : &lv_font_montserrat_12, 0);
    lv_label_set_long_mode(detail, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(detail, 292);
    reactive::bind_theme(detail, view_model().dark_mode_subject(), reactive::ThemeRole::Text);

    reactive::observe_obj(scroll_, view_model().detail_scroll_subject(), scroll_changed_cb, this);
    reactive::observe_obj(scroll_, view_model().detail_subject(), detail_changed_cb, this);
}

void KeyDetailScreen::scroll_changed_cb(lv_observer_t* observer, lv_subject_t* subject) {
    auto* screen = static_cast<KeyDetailScreen*>(lv_observer_get_user_data(observer));
    if (!screen || !screen->scroll_ || !subject) {
        return;
    }
    const int32_t current = lv_subject_get_int(subject);
    const int32_t previous = lv_subject_get_previous_int(subject);
    if (current == previous) {
        return;
    }
    lv_obj_update_layout(screen->scroll_);
    const int32_t current_y = lv_obj_get_scroll_y(screen->scroll_);
    int32_t max_y = current_y + lv_obj_get_scroll_bottom(screen->scroll_);
    if (max_y < 0) {
        max_y = 0;
    }
    // X moves down the text. Stop when the first or last line is still in the pane.
    const int32_t step = current > previous ? 28 : -28;
    int32_t y = current_y + step;
    if (y < 0) {
        y = 0;
    }
    if (y > max_y) {
        y = max_y;
    }
    lv_obj_scroll_to_y(screen->scroll_, y, LV_ANIM_OFF);
}

void KeyDetailScreen::detail_changed_cb(lv_observer_t* observer, lv_subject_t* subject) {
    LV_UNUSED(subject);
    auto* screen = static_cast<KeyDetailScreen*>(lv_observer_get_user_data(observer));
    if (screen && screen->scroll_) {
        lv_obj_scroll_to_y(screen->scroll_, 0, LV_ANIM_OFF);
    }
}

} // namespace screen
