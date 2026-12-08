#include "key_detail_screen.h"

#include "asset_manager.h"
#include "bindings.h"

namespace screen {

KeyDetailScreen::KeyDetailScreen(viewmodel::BaseViewModel& view_model, app::AssetManager& assets)
    : BaseScreen(view_model, assets) {
    init();
}

void KeyDetailScreen::build_content(lv_obj_t* content) {
    auto* status = lv_label_create(content);
    lv_label_bind_text(status, view_model().status_subject(), nullptr);
    auto* status_font = assets().load_standard_font(12, app::StandardFontWeight::Regular);
    lv_obj_set_style_text_font(status, status_font ? status_font : &lv_font_montserrat_12, 0);
    lv_obj_align(status, LV_ALIGN_TOP_LEFT, 8, 4);
    reactive::bind_theme(status, view_model().dark_mode_subject(), reactive::ThemeRole::Text);

    auto* detail = lv_label_create(content);
    lv_label_bind_text(detail, view_model().detail_subject(), nullptr);
    auto* font = assets().load_standard_font(11, app::StandardFontWeight::Regular);
    lv_obj_set_style_text_font(detail, font ? font : &lv_font_montserrat_12, 0);
    lv_label_set_long_mode(detail, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(detail, 304);
    lv_obj_align(detail, LV_ALIGN_TOP_LEFT, 8, 24);
    reactive::bind_theme(detail, view_model().dark_mode_subject(), reactive::ThemeRole::Text);
}

} // namespace screen
