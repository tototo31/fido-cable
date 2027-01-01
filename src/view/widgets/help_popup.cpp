/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#include "help_popup.h"

#include "asset_manager.h"
#include "base_viewmodel.h"
#include "theme.h"

#include <cstddef>
#include <iterator>

namespace view::widgets {
namespace {

struct HelpRow {
    const char* key;
    const char* action;
};

} // namespace

HelpPopup::HelpPopup(lv_obj_t* parent,
                     viewmodel::BaseViewModel& view_model,
                     app::AssetManager& assets)
    : BaseWidgets(parent), view_model_(view_model), assets_(assets) {}

void HelpPopup::build() {
    if (core_obj_ || !parent_) {
        return;
    }

    core_obj_ = lv_obj_create(parent_);
    lv_obj_remove_style_all(core_obj_);
    lv_obj_set_size(core_obj_, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(core_obj_, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(core_obj_, LV_OPA_50, 0);
    lv_obj_add_flag(core_obj_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(core_obj_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(core_obj_, backdrop_clicked_cb, LV_EVENT_CLICKED, this);

    panel_ = lv_obj_create(core_obj_);
    lv_obj_remove_style_all(panel_);
    lv_obj_set_size(panel_, 292, 146);
    lv_obj_center(panel_);
    lv_obj_set_style_radius(panel_, 6, 0);
    lv_obj_set_style_bg_opa(panel_, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(panel_, 1, 0);
    lv_obj_set_style_shadow_width(panel_, 14, 0);
    lv_obj_set_style_shadow_opa(panel_, LV_OPA_20, 0);
    lv_obj_set_style_pad_all(panel_, 0, 0);
    lv_obj_clear_flag(panel_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(panel_, LV_OBJ_FLAG_CLICKABLE);

    title_ = lv_label_create(panel_);
    lv_label_set_text(title_, "Keyboard help");
    auto* title_font = assets_.load_standard_font(15);
    lv_obj_set_style_text_font(title_, title_font ? title_font : &lv_font_montserrat_14, 0);
    lv_obj_align(title_, LV_ALIGN_TOP_LEFT, 12, 9);

    page_badge_ = lv_label_create(panel_);
    auto* badge_font = assets_.load_standard_font(11);
    lv_obj_set_style_text_font(page_badge_, badge_font ? badge_font : &lv_font_montserrat_12, 0);
    lv_obj_set_style_radius(page_badge_, 3, 0);
    lv_obj_set_style_pad_hor(page_badge_, 6, 0);
    lv_obj_set_style_pad_ver(page_badge_, 2, 0);
    lv_obj_align(page_badge_, LV_ALIGN_TOP_RIGHT, -10, 7);

    auto* rows = lv_obj_create(panel_);
    lv_obj_remove_style_all(rows);
    lv_obj_set_size(rows, 268, 90);
    lv_obj_align(rows, LV_ALIGN_TOP_MID, 0, 34);
    lv_obj_set_flex_flow(rows, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(rows, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_row(rows, 0, 0);
    lv_obj_clear_flag(rows, LV_OBJ_FLAG_SCROLLABLE);

    auto* key_font = assets_.load_standard_font(11);
    auto* action_font = assets_.load_standard_font(12, app::StandardFontWeight::Regular);
    for (auto& widgets : rows_) {
        widgets.row = lv_obj_create(rows);
        lv_obj_remove_style_all(widgets.row);
        lv_obj_set_size(widgets.row, LV_PCT(100), 15);
        lv_obj_clear_flag(widgets.row, LV_OBJ_FLAG_SCROLLABLE);

        widgets.key = lv_label_create(widgets.row);
        lv_obj_set_width(widgets.key, 96);
        lv_obj_set_style_text_font(widgets.key, key_font ? key_font : &lv_font_montserrat_12, 0);
        lv_obj_set_style_text_align(widgets.key, LV_TEXT_ALIGN_LEFT, 0);
        lv_obj_align(widgets.key, LV_ALIGN_LEFT_MID, 0, 0);

        widgets.action = lv_label_create(widgets.row);
        lv_obj_set_width(widgets.action, 164);
        lv_obj_set_style_text_font(widgets.action,
                                   action_font ? action_font : &lv_font_montserrat_12,
                                   0);
        lv_obj_align(widgets.action, LV_ALIGN_RIGHT_MID, 0, 0);
    }

    footer_ = lv_label_create(panel_);
    lv_label_set_text(footer_, "Fn+H or ESC closes    PrtSc saves");
    lv_label_set_long_mode(footer_, LV_LABEL_LONG_CLIP);
    auto* footer_font = assets_.load_standard_font(10);
    lv_obj_set_style_text_font(footer_, footer_font ? footer_font : &lv_font_montserrat_10, 0);
    lv_obj_set_style_text_align(footer_, LV_TEXT_ALIGN_LEFT, 0);
    lv_obj_set_size(footer_, LV_SIZE_CONTENT, 12);
    lv_obj_align(footer_, LV_ALIGN_BOTTOM_LEFT, 12, -7);

    lv_subject_add_observer_obj(view_model_.dark_mode_subject(),
                                theme_observer_cb,
                                core_obj_,
                                this);
    lv_subject_add_observer_obj(view_model_.accent_subject(),
                                theme_observer_cb,
                                core_obj_,
                                this);
    apply_theme();
    hide();
}

void HelpPopup::show(model::AppPage page) {
    if (!core_obj_) {
        build();
    }
    if (!core_obj_) {
        return;
    }
    update_rows(page);
    apply_theme();
    lv_obj_move_foreground(core_obj_);
    lv_obj_remove_flag(core_obj_, LV_OBJ_FLAG_HIDDEN);
}

void HelpPopup::hide() {
    if (core_obj_ && lv_obj_is_valid(core_obj_)) {
        lv_obj_add_flag(core_obj_, LV_OBJ_FLAG_HIDDEN);
    }
}

bool HelpPopup::visible() const {
    return core_obj_ && lv_obj_is_valid(core_obj_) &&
           !lv_obj_has_flag(core_obj_, LV_OBJ_FLAG_HIDDEN);
}

void HelpPopup::update_rows(model::AppPage page) {
    auto fill = [this](const char* badge, const HelpRow* rows, std::size_t count) {
        lv_label_set_text(page_badge_, badge);
        for (std::size_t i = 0; i < rows_.size(); ++i) {
            const bool row_visible = i < count;
            if (!row_visible) {
                lv_obj_add_flag(rows_[i].row, LV_OBJ_FLAG_HIDDEN);
                continue;
            }
            lv_obj_remove_flag(rows_[i].row, LV_OBJ_FLAG_HIDDEN);
            lv_label_set_text(rows_[i].key, rows[i].key);
            lv_label_set_text(rows_[i].action, rows[i].action);
        }
    };

    if (page == model::AppPage::Card) {
        const HelpRow rows[] = {
            {"F / X", "Scroll details"},
            {"Enter / R", "Read the card again"},
            {"ESC", "Back to keys"},
        };
        fill("CARD", rows, std::size(rows));
        return;
    }
    if (page == model::AppPage::KeyDetail) {
        if (view_model_.key_pin_active()) {
            const HelpRow rows[] = {
                {"Enter", "Continue"},
                {"Bksp", "Delete a character"},
                {"ESC", "Clear, then cancel"},
            };
            fill("PIN", rows, std::size(rows));
            return;
        }
        const HelpRow rows[] = {
            {"F / X", "Scroll details"},
            {"S", "Set or change PIN"},
            {"Enter / R", "Probe the key again"},
            {"ESC", "Back to keys"},
        };
        fill("INFO", rows, std::size(rows));
        return;
    }
    if (page == model::AppPage::Scan) {
        const HelpRow rows[] = {
            {"Camera", "Point at the browser QR"},
            {"ESC", "Cancel and go back"},
        };
        fill("SCAN", rows, std::size(rows));
        return;
    }
    if (page == model::AppPage::Session) {
        if (view_model_.cable_session().awaiting_pin()) {
            const HelpRow rows[] = {
                {"Enter", "Submit the PIN"},
                {"Bksp", "Delete a character"},
                {"ESC", "Clear, then leave"},
            };
            fill("PIN", rows, std::size(rows));
            return;
        }
        const HelpRow rows[] = {
            {"Enter", "Send getInfo"},
            {"R", "Restart the session"},
            {"ESC", "Back to keys"},
            {"PIN", "Asked only if required"},
            {"Card", "Keep it on reader/cap"},
        };
        fill("HYBRID", rows, std::size(rows));
        return;
    }

    if (view_model_.showing_pcsc()) {
        const HelpRow rows[] = {
            {"5", "Back to USB keys"},
            {"8", "Read the card"},
            {"R", "Refresh readers"},
            {"6 / Enter", "Scan a browser QR"},
            {"7", "Color, hold for theme"},
            {"4", "Hold to quit"},
        };
        fill("READERS", rows, std::size(rows));
        return;
    }
    if (view_model_.card_row_selected()) {
        const HelpRow rows[] = {
            {"F / X", "Previous or next row"},
            {"8", "Read this card"},
            {"6 / Enter", "Scan a browser QR"},
            {"7", "Color, hold for theme"},
            {view_model_.pcsc_supported() ? "5" : "R",
             view_model_.pcsc_supported() ? "Show PC/SC readers" : "Refresh the list"},
            {"4", "Hold to quit"},
        };
        fill("KEYS", rows, std::size(rows));
        return;
    }
    if (view_model_.pcsc_supported()) {
        const HelpRow rows[] = {
            {"F / X", "Previous or next row"},
            {"6 / Enter", "Scan a browser QR"},
            {"8", "Open key info"},
            {"5", "Show PC/SC readers"},
            {"7", "Color, hold for theme"},
            {"4", "Hold to quit"},
        };
        fill("KEYS", rows, std::size(rows));
        return;
    }
    const HelpRow rows[] = {
        {"F / X", "Previous or next key"},
        {"6 / Enter", "Scan a browser QR"},
        {"8", "Open key info"},
        {"7", "Color, hold for theme"},
        {"R", "Refresh the list"},
        {"4", "Hold to quit"},
    };
    fill("KEYS", rows, std::size(rows));
}

void HelpPopup::apply_theme() {
    if (!panel_) {
        return;
    }
    const auto colors = view::palette(view_model_.is_dark_mode(), view_model_.accent());
    lv_obj_set_style_bg_color(panel_, colors.surface, 0);
    lv_obj_set_style_border_color(panel_, colors.border, 0);
    lv_obj_set_style_shadow_color(panel_, lv_color_black(), 0);
    lv_obj_set_style_text_color(title_, colors.text, 0);
    lv_obj_set_style_bg_color(page_badge_, colors.primary, 0);
    lv_obj_set_style_bg_opa(page_badge_, LV_OPA_20, 0);
    lv_obj_set_style_text_color(page_badge_, colors.primary, 0);
    lv_obj_set_style_text_color(footer_, colors.text_disabled, 0);
    for (auto& row : rows_) {
        lv_obj_set_style_text_color(row.key, colors.primary, 0);
        lv_obj_set_style_text_color(row.action, colors.text, 0);
    }
}

void HelpPopup::backdrop_clicked_cb(lv_event_t* event) {
    auto* popup = static_cast<HelpPopup*>(lv_event_get_user_data(event));
    if (popup && lv_event_get_target(event) == popup->core_obj_) {
        popup->hide();
    }
}

void HelpPopup::theme_observer_cb(lv_observer_t* observer, lv_subject_t*) {
    auto* popup = static_cast<HelpPopup*>(lv_observer_get_user_data(observer));
    if (popup) {
        popup->apply_theme();
    }
}

} // namespace view::widgets
