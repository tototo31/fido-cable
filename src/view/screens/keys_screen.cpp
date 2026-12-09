#include "keys_screen.h"

#include "asset_manager.h"
#include "bindings.h"

namespace screen {

KeysScreen::KeysScreen(viewmodel::BaseViewModel& view_model, app::AssetManager& assets)
    : BaseScreen(view_model, assets) {
    init();
}

void KeysScreen::build_content(lv_obj_t* content) {
    status_ = lv_label_create(content);
    lv_label_bind_text(status_, view_model().status_subject(), nullptr);
    auto* status_font = assets().load_standard_font(12, app::StandardFontWeight::Regular);
    lv_obj_set_style_text_font(status_, status_font ? status_font : &lv_font_montserrat_12, 0);
    lv_obj_align(status_, LV_ALIGN_TOP_LEFT, 8, 4);
    reactive::bind_theme(status_, view_model().dark_mode_subject(), reactive::ThemeRole::Text);

    list_ = lv_label_create(content);
    lv_label_bind_text(list_, view_model().device_list_subject(), nullptr);
    auto* list_font = assets().load_standard_font(12, app::StandardFontWeight::Regular);
    lv_obj_set_style_text_font(list_, list_font ? list_font : &lv_font_montserrat_12, 0);
    lv_label_set_long_mode(list_, LV_LABEL_LONG_CLIP);
    lv_obj_set_size(list_, 304, 72);
    lv_obj_align(list_, LV_ALIGN_TOP_LEFT, 8, 20);
    reactive::bind_theme(list_, view_model().dark_mode_subject(), reactive::ThemeRole::Text);

    pcsc_ = lv_label_create(content);
    lv_label_bind_text(pcsc_, view_model().pcsc_status_subject(), nullptr);
    auto* pcsc_font = assets().load_standard_font(12, app::StandardFontWeight::Regular);
    lv_obj_set_style_text_font(pcsc_, pcsc_font ? pcsc_font : &lv_font_montserrat_12, 0);
    lv_label_set_long_mode(pcsc_, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_line_space(pcsc_, 0, 0);
    lv_obj_set_size(pcsc_, 304, 92);
    lv_obj_align(pcsc_, LV_ALIGN_TOP_LEFT, 8, 2);
    reactive::bind_theme(pcsc_, view_model().dark_mode_subject(), reactive::ThemeRole::Text);

    hint_ = lv_label_create(content);
    auto* hint_font = assets().load_standard_font(10, app::StandardFontWeight::Regular);
    lv_obj_set_style_text_font(hint_, hint_font ? hint_font : &lv_font_montserrat_10, 0);
    lv_obj_align(hint_, LV_ALIGN_BOTTOM_MID, 0, -2);
    reactive::bind_theme(hint_, view_model().dark_mode_subject(), reactive::ThemeRole::Text);

    reactive::observe_obj(content, view_model().show_pcsc_subject(), source_changed_cb, this);
    reactive::observe_obj(content, view_model().pcsc_available_subject(), source_changed_cb, this);
    apply_source();
}

void KeysScreen::apply_source() {
    const bool show_pcsc = view_model().showing_pcsc() && view_model().pcsc_available();
    if (show_pcsc) {
        lv_obj_add_flag(status_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(list_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(pcsc_, LV_OBJ_FLAG_HIDDEN);
        lv_label_set_text(hint_, "5=USB keys  8=read card");
        return;
    }

    lv_obj_remove_flag(status_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_remove_flag(list_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(pcsc_, LV_OBJ_FLAG_HIDDEN);
    if (view_model().pcsc_available()) {
        lv_label_set_text(hint_, "5=PC/SC  F/X=select  Enter=info  S=scan");
    } else {
        lv_label_set_text(hint_, "F/X=select  Enter=info  S=scan");
    }
}

void KeysScreen::source_changed_cb(lv_observer_t* observer, lv_subject_t* subject) {
    LV_UNUSED(subject);
    auto* screen = static_cast<KeysScreen*>(lv_observer_get_user_data(observer));
    if (screen) {
        screen->apply_source();
    }
}

} // namespace screen
