/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#include "navbar.h"

#include "asset_manager.h"
#include "bindings.h"
#include "linux_input.h"
#include "theme.h"
#include "ui_const.h"

namespace view::widgets {
namespace {

struct IconSpec {
    const char* text;
    lv_event_cb_t click_cb;
};

constexpr std::array<int32_t, 5> kNavButtonXOffsets = {30, 17, 2, -15, -30};

struct ShortcutSpec {
    const char* key;
    const char* action;
};

} // namespace

NavBar::NavBar(lv_obj_t* parent, viewmodel::BaseViewModel& view_model, app::AssetManager& assets)
    : BaseWidgets(parent), view_model_(view_model), assets_(assets) {}

NavBar::~NavBar() {
    for (size_t i = 0; i < icon_buttons_.size(); ++i) {
        if (icon_buttons_[i]) {
            platform::unregister_nav_button(i, icon_buttons_[i]->root());
        }
    }

    if (page_observer_) {
        lv_observer_remove(page_observer_);
        page_observer_ = nullptr;
    }
    if (theme_observer_) {
        lv_observer_remove(theme_observer_);
        theme_observer_ = nullptr;
    }
    if (accent_observer_) {
        lv_observer_remove(accent_observer_);
        accent_observer_ = nullptr;
    }
    if (pcsc_observer_) {
        lv_observer_remove(pcsc_observer_);
        pcsc_observer_ = nullptr;
    }
    if (source_observer_) {
        lv_observer_remove(source_observer_);
        source_observer_ = nullptr;
    }
    if (hidraw_observer_) {
        lv_observer_remove(hidraw_observer_);
        hidraw_observer_ = nullptr;
    }
    if (reader_observer_) {
        lv_observer_remove(reader_observer_);
        reader_observer_ = nullptr;
    }
    if (card_row_observer_) {
        lv_observer_remove(card_row_observer_);
        card_row_observer_ = nullptr;
    }
    if (pin_observer_) {
        lv_observer_remove(pin_observer_);
        pin_observer_ = nullptr;
    }
}

void NavBar::build() {
    if (core_obj_) {
        return;
    }

    core_obj_ = lv_obj_create(parent_);
    lv_obj_remove_style_all(core_obj_);
    lv_obj_set_size(core_obj_, LV_PCT(100), kNavBarHeight);
    lv_obj_align(core_obj_, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_clear_flag(core_obj_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_flex_flow(core_obj_, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(core_obj_, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_left(core_obj_, 8, 0);
    lv_obj_set_style_pad_right(core_obj_, 8, 0);
    reactive::bind_theme(core_obj_, view_model_.dark_mode_subject(), reactive::ThemeRole::Bar);

    create_icon_buttons();
    create_shortcut_hints();
    page_observer_ = reactive::observe_obj(core_obj_, view_model_.current_page_subject(), update_icons_cb, this);
    theme_observer_ = reactive::observe_obj(core_obj_, view_model_.dark_mode_subject(), update_icons_cb, this);
    accent_observer_ = reactive::observe_obj(core_obj_, view_model_.accent_subject(), update_icons_cb, this);
    pcsc_observer_ = reactive::observe_obj(core_obj_, view_model_.pcsc_available_subject(), update_icons_cb, this);
    source_observer_ = reactive::observe_obj(core_obj_, view_model_.show_pcsc_subject(), update_icons_cb, this);
    hidraw_observer_ = reactive::observe_obj(core_obj_, view_model_.hidraw_present_subject(), update_icons_cb, this);
    reader_observer_ = reactive::observe_obj(core_obj_, view_model_.pcsc_reader_present_subject(), update_icons_cb, this);
    card_row_observer_ = reactive::observe_obj(core_obj_, view_model_.card_row_subject(), update_icons_cb, this);
    pin_observer_ = reactive::observe_obj(core_obj_, view_model_.key_pin_length_subject(), update_icons_cb, this);
    update_icon_buttons();
}

void NavBar::create_shortcut_hints() {
    shortcut_bar_ = lv_obj_create(core_obj_);
    lv_obj_remove_style_all(shortcut_bar_);
    lv_obj_set_size(shortcut_bar_, LV_PCT(100), LV_PCT(100));
    lv_obj_set_flex_flow(shortcut_bar_, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(shortcut_bar_, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_hor(shortcut_bar_, 10, 0);
    lv_obj_clear_flag(shortcut_bar_, LV_OBJ_FLAG_SCROLLABLE);

    const lv_font_t* key_font = assets_.load_standard_font(14);
    if (!key_font) {
        key_font = &lv_font_montserrat_14;
    }
    const lv_font_t* text_font = assets_.load_standard_font(14, app::StandardFontWeight::Regular);
    if (!text_font) {
        text_font = &lv_font_montserrat_14;
    }

    for (size_t index = 0; index < shortcut_items_.size(); ++index) {
        auto* item = lv_obj_create(shortcut_bar_);
        lv_obj_remove_style_all(item);
        lv_obj_set_size(item, LV_SIZE_CONTENT, LV_PCT(100));
        lv_obj_set_flex_flow(item, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(item, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_column(item, 3, 0);
        lv_obj_clear_flag(item, LV_OBJ_FLAG_SCROLLABLE);
        shortcut_items_[index] = item;

        auto* key = lv_label_create(item);
        lv_label_set_text(key, "");
        lv_obj_set_style_text_font(key, key_font, 0);
        shortcut_key_labels_[index] = key;

        auto* label = lv_label_create(item);
        lv_label_set_text(label, "");
        lv_obj_set_style_text_font(label, text_font, 0);
        reactive::bind_theme(label, view_model_.dark_mode_subject(), reactive::ThemeRole::Text);
        shortcut_action_labels_[index] = label;
    }
}

void NavBar::create_icon_buttons() {
    const auto light_color = view::palette(false).text;
    const auto dark_color = view::palette(true).text;
    icon_font_ = assets_.load_font("Phosphor-Fill.ttf", 22);

    for (size_t i = 0; i < icon_buttons_.size(); ++i) {
        icon_buttons_[i] = std::make_unique<IconButton>(core_obj_,
                                                        view_model_,
                                                        32,
                                                        24,
                                                        "",
                                                        icon_font_ ? icon_font_ : &lv_font_montserrat_14,
                                                        light_color,
                                                        dark_color,
                                                        nullptr,
                                                        &view_model_,
                                                        true);
        icon_buttons_[i]->build();
        lv_obj_set_style_translate_x(icon_buttons_[i]->root(), kNavButtonXOffsets[i], 0);
        platform::register_nav_button(i, icon_buttons_[i]->root());
    }
}

void NavBar::update_icon_buttons() {
    const bool is_home = view_model_.current_page() == model::AppPage::Keys;
    const bool is_dark_mode = view_model_.is_dark_mode();
    const auto colors = view::palette(is_dark_mode, view_model_.accent());
    const char* theme_icon = is_dark_mode ? ICON_SUN : ICON_MOON;

    const bool pcsc_supported = view_model_.pcsc_supported();
    const bool read_card = pcsc_supported && (view_model_.showing_pcsc() || view_model_.card_row_selected());
    const char* source_icon = view_model_.showing_pcsc() ? ICON_USB : ICON_CREDIT_CARD;
    const std::array<IconSpec, 5> home_icons = {{
        {ICON_SIGN_OUT, request_quit_cb},
        {pcsc_supported ? source_icon : "", pcsc_supported ? toggle_keys_source_cb : nullptr},
        {ICON_CAMERA, begin_scan_cb},
        {theme_icon, toggle_theme_cb},
        {ICON_INFO, read_card ? interrogate_card_cb : open_selected_cb},
    }};
    const std::array<IconSpec, 5> sub_icons = {{
        {"", nullptr},
        {"", nullptr},
        {"", nullptr},
        {"", nullptr},
        {"", go_back_cb},
    }};

    platform::set_nav_shortcut_mode(!is_home);
    update_shortcut_hints();
    for (auto* key_label : shortcut_key_labels_) {
        if (key_label) {
            lv_obj_set_style_text_color(key_label, colors.primary, 0);
        }
    }
    if (shortcut_bar_) {
        if (is_home) {
            lv_obj_add_flag(shortcut_bar_, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_remove_flag(shortcut_bar_, LV_OBJ_FLAG_HIDDEN);
        }
    }

    const auto& icons = is_home ? home_icons : sub_icons;
    for (size_t i = 0; i < icon_buttons_.size(); ++i) {
        auto& button = icon_buttons_[i];
        if (!button) {
            continue;
        }

        button->set_text(icons[i].text);
        if (button->root()) {
            if (is_home) {
                lv_obj_remove_flag(button->root(), LV_OBJ_FLAG_HIDDEN);
            } else {
                lv_obj_add_flag(button->root(), LV_OBJ_FLAG_HIDDEN);
            }
            lv_obj_remove_event_cb(button->root(), toggle_theme_cb);
            lv_obj_remove_event_cb(button->root(), toggle_keys_source_cb);
            lv_obj_remove_event_cb(button->root(), begin_scan_cb);
            lv_obj_remove_event_cb(button->root(), open_selected_cb);
            lv_obj_remove_event_cb(button->root(), interrogate_card_cb);
            lv_obj_remove_event_cb(button->root(), go_back_cb);
            lv_obj_remove_event_cb(button->root(), request_quit_cb);
            if (icons[i].click_cb) {
                lv_obj_add_event_cb(button->root(), icons[i].click_cb, LV_EVENT_CLICKED, &view_model_);
                button->set_enabled(true);
            } else {
                button->set_enabled(false);
            }
            if (i == 1) {
                const bool hardware_present = view_model_.showing_pcsc() ? view_model_.hidraw_present()
                                                                         : view_model_.pcsc_reader_present();
                if (is_home && view_model_.pcsc_available() && hardware_present) {
                    button->set_colors(lv_color_hex(view::color::light::kSuccess),
                                       lv_color_hex(view::color::dark::kSuccess));
                } else {
                    button->set_colors(view::palette(false).text, view::palette(true).text);
                }
            } else if (i == 3) {
                button->set_colors(view::palette(false, view_model_.accent()).primary,
                                   view::palette(true, view_model_.accent()).primary);
            }
        }
    }
}

void NavBar::update_shortcut_hints() {
    // Only advertise keys that actually do something on each subpage.
    std::array<ShortcutSpec, 3> shortcuts{{
        {"", ""},
        {"", ""},
        {"", ""},
    }};
    switch (view_model_.current_page()) {
    case model::AppPage::KeyDetail:
        if (view_model_.key_pin_active()) {
            shortcuts = {{
                {"ESC", "Cancel"},
                {"", ""},
                {"Enter", "Next"},
            }};
        } else {
            shortcuts = {{
                {"ESC", "Back"},
                {"F/X", "Scroll"},
                {"S", "PIN"},
            }};
        }
        break;
    case model::AppPage::Scan:
        shortcuts = {{
            {"ESC", "Cancel"},
            {"", ""},
            {"", ""},
        }};
        break;
    case model::AppPage::Session:
        shortcuts = {{
            {"ESC", "Back"},
            {"", ""},
            {"", ""},
        }};
        break;
    case model::AppPage::Card:
        shortcuts = {{
            {"ESC", "Back"},
            {"F/X", "Scroll"},
            {"R", "Retry"},
        }};
        break;
    case model::AppPage::Keys:
    default:
        break;
    }

    for (size_t i = 0; i < shortcut_items_.size(); ++i) {
        const bool show = shortcuts[i].key[0] != '\0';
        if (shortcut_items_[i]) {
            if (show) {
                lv_obj_remove_flag(shortcut_items_[i], LV_OBJ_FLAG_HIDDEN);
            } else {
                lv_obj_add_flag(shortcut_items_[i], LV_OBJ_FLAG_HIDDEN);
            }
        }
        if (shortcut_key_labels_[i]) {
            lv_label_set_text(shortcut_key_labels_[i], shortcuts[i].key);
        }
        if (shortcut_action_labels_[i]) {
            lv_label_set_text(shortcut_action_labels_[i], shortcuts[i].action);
        }
    }
}

void NavBar::toggle_theme_cb(lv_event_t* event) {
    auto* view_model = static_cast<viewmodel::BaseViewModel*>(lv_event_get_user_data(event));
    if (view_model) {
        view_model->cycle_accent();
    }
}

void NavBar::toggle_keys_source_cb(lv_event_t* event) {
    auto* view_model = static_cast<viewmodel::BaseViewModel*>(lv_event_get_user_data(event));
    if (view_model) {
        view_model->toggle_keys_source();
    }
}

void NavBar::begin_scan_cb(lv_event_t* event) {
    auto* view_model = static_cast<viewmodel::BaseViewModel*>(lv_event_get_user_data(event));
    if (view_model) {
        view_model->begin_scan();
    }
}

void NavBar::open_selected_cb(lv_event_t* event) {
    auto* view_model = static_cast<viewmodel::BaseViewModel*>(lv_event_get_user_data(event));
    if (view_model) {
        view_model->open_selected_device();
    }
}

void NavBar::interrogate_card_cb(lv_event_t* event) {
    auto* view_model = static_cast<viewmodel::BaseViewModel*>(lv_event_get_user_data(event));
    if (view_model) {
        view_model->interrogate_card();
    }
}

void NavBar::go_back_cb(lv_event_t* event) {
    auto* view_model = static_cast<viewmodel::BaseViewModel*>(lv_event_get_user_data(event));
    if (view_model) {
        view_model->go_back();
    }
}

void NavBar::request_quit_cb(lv_event_t* event) {
    auto* view_model = static_cast<viewmodel::BaseViewModel*>(lv_event_get_user_data(event));
    if (view_model) {
        view_model->request_quit();
    }
}

void NavBar::update_icons_cb(lv_observer_t* observer, lv_subject_t* subject) {
    LV_UNUSED(subject);
    auto* nav_bar = static_cast<NavBar*>(lv_observer_get_user_data(observer));
    if (nav_bar) {
        nav_bar->update_icon_buttons();
    }
}

} // namespace view::widgets
