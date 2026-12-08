#include "keys_screen.h"

#include "asset_manager.h"
#include "bindings.h"

namespace screen {

KeysScreen::KeysScreen(viewmodel::BaseViewModel& view_model, app::AssetManager& assets)
    : BaseScreen(view_model, assets) {
    init();
}

void KeysScreen::build_content(lv_obj_t* content) {
    auto* status = lv_label_create(content);
    lv_label_bind_text(status, view_model().status_subject(), nullptr);
    auto* status_font = assets().load_standard_font(12, app::StandardFontWeight::Regular);
    lv_obj_set_style_text_font(status, status_font ? status_font : &lv_font_montserrat_12, 0);
    lv_obj_align(status, LV_ALIGN_TOP_LEFT, 8, 4);
    reactive::bind_theme(status, view_model().dark_mode_subject(), reactive::ThemeRole::Text);

    auto* list = lv_label_create(content);
    lv_label_bind_text(list, view_model().device_list_subject(), nullptr);
    auto* list_font = assets().load_standard_font(12, app::StandardFontWeight::Regular);
    lv_obj_set_style_text_font(list, list_font ? list_font : &lv_font_montserrat_12, 0);
    lv_label_set_long_mode(list, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(list, 300);
    lv_obj_align(list, LV_ALIGN_TOP_LEFT, 8, 24);
    reactive::bind_theme(list, view_model().dark_mode_subject(), reactive::ThemeRole::Text);

    auto* hint = lv_label_create(content);
    lv_label_set_text(hint, "Z/C=select  Enter=info  S=scan");
    auto* hint_font = assets().load_standard_font(10, app::StandardFontWeight::Regular);
    lv_obj_set_style_text_font(hint, hint_font ? hint_font : &lv_font_montserrat_10, 0);
    lv_obj_align(hint, LV_ALIGN_BOTTOM_MID, 0, -2);
    reactive::bind_theme(hint, view_model().dark_mode_subject(), reactive::ThemeRole::Text);
}

} // namespace screen
