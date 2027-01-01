#include "keys_screen.h"

#include "asset_manager.h"
#include "bindings.h"
#include "theme.h"

#include <string>
#include <vector>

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
    lv_obj_set_width(status_, 220);
    lv_label_set_long_mode(status_, LV_LABEL_LONG_DOT);
    lv_obj_align(status_, LV_ALIGN_TOP_LEFT, 8, 4);
    reactive::bind_theme(status_, view_model().dark_mode_subject(), reactive::ThemeRole::Text);

    list_ = lv_obj_create(content);
    lv_obj_remove_style_all(list_);
    lv_obj_set_size(list_, 304, 76);
    lv_obj_align(list_, LV_ALIGN_TOP_LEFT, 8, 18);
    lv_obj_set_flex_flow(list_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(list_, 1, 0);
    lv_obj_set_scroll_dir(list_, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(list_, LV_SCROLLBAR_MODE_OFF);
    lv_obj_add_flag(list_, LV_OBJ_FLAG_SCROLLABLE);
    reactive::observe_obj(list_, view_model().device_list_subject(), list_changed_cb, this);
    reactive::observe_obj(list_, view_model().selected_index_subject(), list_changed_cb, this);
    reactive::observe_obj(list_, view_model().dark_mode_subject(), list_changed_cb, this);
    reactive::observe_obj(list_, view_model().accent_subject(), list_changed_cb, this);
    rebuild_list();

    pcsc_status_ = lv_label_create(content);
    lv_obj_set_style_text_font(pcsc_status_, status_font ? status_font : &lv_font_montserrat_12, 0);
    lv_obj_set_width(pcsc_status_, 220);
    lv_label_set_long_mode(pcsc_status_, LV_LABEL_LONG_DOT);
    lv_obj_align(pcsc_status_, LV_ALIGN_TOP_LEFT, 8, 4);
    reactive::bind_theme(pcsc_status_, view_model().dark_mode_subject(), reactive::ThemeRole::Text);

    cap_status_ = lv_label_create(content);
    lv_label_set_text(cap_status_, "Cap NFC");
    lv_obj_set_style_text_font(cap_status_, status_font ? status_font : &lv_font_montserrat_12, 0);
    lv_obj_align(cap_status_, LV_ALIGN_TOP_RIGHT, -8, 4);
    lv_obj_add_flag(cap_status_, LV_OBJ_FLAG_HIDDEN);

    pcsc_list_ = lv_obj_create(content);
    lv_obj_remove_style_all(pcsc_list_);
    lv_obj_set_size(pcsc_list_, 304, 76);
    lv_obj_align(pcsc_list_, LV_ALIGN_TOP_LEFT, 8, 18);
    lv_obj_set_flex_flow(pcsc_list_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(pcsc_list_, 1, 0);
    lv_obj_set_scroll_dir(pcsc_list_, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(pcsc_list_, LV_SCROLLBAR_MODE_OFF);
    lv_obj_add_flag(pcsc_list_, LV_OBJ_FLAG_SCROLLABLE);
    reactive::observe_obj(pcsc_list_, view_model().pcsc_status_subject(), readers_changed_cb, this);
    reactive::observe_obj(pcsc_list_, view_model().dark_mode_subject(), readers_changed_cb, this);
    reactive::observe_obj(pcsc_list_, view_model().accent_subject(), readers_changed_cb, this);
    rebuild_readers();

    hint_ = lv_label_create(content);
    auto* hint_font = assets().load_standard_font(10, app::StandardFontWeight::Regular);
    lv_obj_set_style_text_font(hint_, hint_font ? hint_font : &lv_font_montserrat_10, 0);
    lv_obj_align(hint_, LV_ALIGN_BOTTOM_MID, 0, -2);
    lv_label_set_text(hint_, "Fn+H  Help");

    reactive::observe_obj(content, view_model().show_pcsc_subject(), source_changed_cb, this);
    reactive::observe_obj(content, view_model().pcsc_available_subject(), source_changed_cb, this);
    reactive::observe_obj(content, view_model().card_row_subject(), source_changed_cb, this);
    reactive::observe_obj(content, view_model().st25r_ready_subject(), source_changed_cb, this);
    reactive::observe_obj(content, view_model().dark_mode_subject(), source_changed_cb, this);
    reactive::observe_obj(content, view_model().accent_subject(), source_changed_cb, this);
    apply_source();
}

void KeysScreen::apply_cap_indicator() {
    if (!cap_status_ || !lv_obj_is_valid(cap_status_)) {
        return;
    }
    if (!view_model().st25r_ready()) {
        lv_obj_add_flag(cap_status_, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    const auto colors = view::palette(view_model().is_dark_mode(), view_model().accent());
    lv_obj_set_style_text_color(cap_status_, colors.success, 0);
    lv_obj_remove_flag(cap_status_, LV_OBJ_FLAG_HIDDEN);
}

void KeysScreen::apply_source() {
    const auto colors = view::palette(view_model().is_dark_mode(), view_model().accent());
    lv_obj_set_style_text_color(hint_, colors.text_disabled, 0);
    apply_cap_indicator();

    const bool show_pcsc = view_model().showing_pcsc();
    if (show_pcsc) {
        lv_obj_add_flag(status_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(list_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(pcsc_status_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(pcsc_list_, LV_OBJ_FLAG_HIDDEN);
        return;
    }

    lv_obj_remove_flag(status_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_remove_flag(list_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(pcsc_status_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(pcsc_list_, LV_OBJ_FLAG_HIDDEN);
}

void KeysScreen::rebuild_list() {
    if (!list_ || !lv_obj_is_valid(list_)) {
        return;
    }

    lv_obj_clean(list_);
    const char* raw = lv_subject_get_string(view_model().device_list_subject());
    const std::string text = raw ? raw : "";
    if (text.empty()) {
        return;
    }

    const int selected = lv_subject_get_int(view_model().selected_index_subject());
    const bool dark = view_model().is_dark_mode();
    const auto colors = view::palette(dark, view_model().accent());
    const lv_color_t on_primary = dark ? colors.background : lv_color_white();
    const lv_font_t* font = assets().load_standard_font(12, app::StandardFontWeight::Regular);
    if (!font) {
        font = &lv_font_montserrat_12;
    }

    lv_obj_t* selected_row = nullptr;
    int index = 0;
    std::size_t start = 0;
    while (start <= text.size()) {
        const std::size_t end = text.find('\n', start);
        const std::size_t stop = end == std::string::npos ? text.size() : end;
        std::string line = text.substr(start, stop - start);
        if (!line.empty() && (line[0] == '>' || line[0] == ' ')) {
            line.erase(0, 1);
        }
        const bool placeholder = line == "(none)";

        auto* row = lv_obj_create(list_);
        lv_obj_remove_style_all(row);
        lv_obj_set_width(row, LV_PCT(100));
        lv_obj_set_height(row, lv_font_get_line_height(font) + 4);
        lv_obj_set_style_radius(row, 4, 0);
        lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_clear_flag(row, LV_OBJ_FLAG_CLICKABLE);

        auto* label = lv_label_create(row);
        lv_label_set_text(label, line.c_str());
        lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
        lv_obj_set_width(label, 292);
        lv_obj_set_style_text_font(label, font, 0);
        lv_obj_align(label, LV_ALIGN_LEFT_MID, 6, 0);

        const bool is_selected = !placeholder && index == selected;
        if (is_selected) {
            lv_obj_set_style_bg_color(row, colors.primary, 0);
            lv_obj_set_style_bg_opa(row, LV_OPA_COVER, 0);
            lv_obj_set_style_text_color(label, on_primary, 0);
            selected_row = row;
        } else {
            lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
            lv_obj_set_style_text_color(label, placeholder ? colors.text_disabled : colors.text, 0);
        }

        if (end == std::string::npos) {
            break;
        }
        start = end + 1;
        ++index;
    }

    if (selected_row) {
        lv_obj_scroll_to_view(selected_row, LV_ANIM_OFF);
    }
}

void KeysScreen::rebuild_readers() {
    if (!pcsc_list_ || !lv_obj_is_valid(pcsc_list_)) {
        return;
    }

    lv_obj_clean(pcsc_list_);
    const char* raw = lv_subject_get_string(view_model().pcsc_status_subject());
    const std::string text = raw ? raw : "";
    std::string status = "PC/SC";
    std::vector<std::string> rows;
    if (!text.empty()) {
        std::size_t start = 0;
        bool first = true;
        while (start <= text.size()) {
            const std::size_t end = text.find('\n', start);
            const std::size_t stop = end == std::string::npos ? text.size() : end;
            const std::string line = text.substr(start, stop - start);
            if (first) {
                status = line.empty() ? status : line;
                first = false;
            } else if (!line.empty()) {
                rows.push_back(line);
            }
            if (end == std::string::npos) {
                break;
            }
            start = end + 1;
        }
    }
    if (pcsc_status_) {
        lv_label_set_text(pcsc_status_, status.c_str());
    }

    const auto colors = view::palette(view_model().is_dark_mode(), view_model().accent());
    const lv_font_t* font = assets().load_standard_font(12, app::StandardFontWeight::Regular);
    if (!font) {
        font = &lv_font_montserrat_12;
    }

    if (rows.empty()) {
        rows.push_back("(none)");
    }

    for (const auto& line : rows) {
        std::string state;
        std::string label_text = line;
        const auto tab = line.find('\t');
        if (tab != std::string::npos) {
            state = line.substr(0, tab);
            label_text = line.substr(tab + 1);
        }
        const bool placeholder = label_text == "(none)";

        auto* row = lv_obj_create(pcsc_list_);
        lv_obj_remove_style_all(row);
        lv_obj_set_width(row, LV_PCT(100));
        lv_obj_set_height(row, lv_font_get_line_height(font) + 4);
        lv_obj_set_style_radius(row, 4, 0);
        lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_clear_flag(row, LV_OBJ_FLAG_CLICKABLE);

        auto* label = lv_label_create(row);
        lv_label_set_text(label, label_text.c_str());
        lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
        lv_obj_set_width(label, 292);
        lv_obj_set_style_text_font(label, font, 0);
        lv_obj_align(label, LV_ALIGN_LEFT_MID, 6, 0);

        const bool present = !placeholder && state == "present";
        if (present) {
            const bool dark = view_model().is_dark_mode();
            lv_obj_set_style_bg_color(row, colors.primary, 0);
            lv_obj_set_style_bg_opa(row, LV_OPA_COVER, 0);
            lv_obj_set_style_text_color(label, dark ? colors.background : lv_color_white(), 0);
        } else {
            lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
            lv_color_t color = colors.text_disabled;
            if (!placeholder && state == "mute") {
                color = colors.warning;
            }
            lv_obj_set_style_text_color(label, color, 0);
        }
    }
}

void KeysScreen::list_changed_cb(lv_observer_t* observer, lv_subject_t* subject) {
    LV_UNUSED(subject);
    auto* screen = static_cast<KeysScreen*>(lv_observer_get_user_data(observer));
    if (screen) {
        screen->rebuild_list();
    }
}

void KeysScreen::readers_changed_cb(lv_observer_t* observer, lv_subject_t* subject) {
    LV_UNUSED(subject);
    auto* screen = static_cast<KeysScreen*>(lv_observer_get_user_data(observer));
    if (screen) {
        screen->rebuild_readers();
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
