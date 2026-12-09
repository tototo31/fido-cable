#include "card_screen.h"

#include "asset_manager.h"
#include "bindings.h"

namespace screen {

CardScreen::CardScreen(viewmodel::BaseViewModel& view_model, app::AssetManager& assets)
    : BaseScreen(view_model, assets) {
    init();
}

void CardScreen::build_content(lv_obj_t* content) {
    scroll_ = lv_obj_create(content);
    lv_obj_remove_style_all(scroll_);
    lv_obj_set_size(scroll_, LV_PCT(100), LV_PCT(100));
    lv_obj_set_scroll_dir(scroll_, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(scroll_, LV_SCROLLBAR_MODE_AUTO);
    lv_obj_set_style_pad_left(scroll_, 8, 0);
    lv_obj_set_style_pad_right(scroll_, 12, 0);
    lv_obj_set_style_pad_top(scroll_, 4, 0);
    lv_obj_set_style_pad_bottom(scroll_, 4, 0);
    lv_obj_set_style_bg_opa(scroll_, LV_OPA_COVER, LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_color(scroll_, lv_color_hex(0x888888), LV_PART_SCROLLBAR);
    lv_obj_set_style_width(scroll_, 4, LV_PART_SCROLLBAR);
    lv_obj_set_style_radius(scroll_, 2, LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_opa(scroll_, LV_OPA_TRANSP, 0);

    auto* body = lv_label_create(scroll_);
    lv_label_bind_text(body, view_model().card_detail_subject(), nullptr);
    auto* font = assets().load_standard_font(12, app::StandardFontWeight::Regular);
    lv_obj_set_style_text_font(body, font ? font : &lv_font_montserrat_12, 0);
    lv_label_set_long_mode(body, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(body, 292);
    reactive::bind_theme(body, view_model().dark_mode_subject(), reactive::ThemeRole::Text);

    reactive::observe_obj(scroll_, view_model().card_scroll_subject(), scroll_changed_cb, this);
    reactive::observe_obj(scroll_, view_model().card_detail_subject(), detail_changed_cb, this);
}

void CardScreen::scroll_changed_cb(lv_observer_t* observer, lv_subject_t* subject) {
    auto* screen = static_cast<CardScreen*>(lv_observer_get_user_data(observer));
    if (!screen || !screen->scroll_ || !subject) {
        return;
    }
    const int32_t current = lv_subject_get_int(subject);
    const int32_t previous = lv_subject_get_previous_int(subject);
    if (current == previous) {
        return;
    }
    const int32_t step = current > previous ? 28 : -28;
    lv_obj_scroll_by(screen->scroll_, 0, step, LV_ANIM_OFF);
}

void CardScreen::detail_changed_cb(lv_observer_t* observer, lv_subject_t* subject) {
    LV_UNUSED(subject);
    auto* screen = static_cast<CardScreen*>(lv_observer_get_user_data(observer));
    if (screen && screen->scroll_) {
        lv_obj_scroll_to_y(screen->scroll_, 0, LV_ANIM_OFF);
    }
}

} // namespace screen
