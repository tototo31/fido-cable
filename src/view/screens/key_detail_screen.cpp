#include "key_detail_screen.h"

#include "asset_manager.h"
#include "bindings.h"
#include "theme.h"

#include <string>
#include <vector>

namespace screen {
namespace {

const lv_font_t* font_or(const lv_font_t* font, const lv_font_t* fallback) {
    return font ? font : fallback;
}

bool is_section_title(const std::string& line) {
    return line == "Versions" || line == "AAGUID" || line == "Options" || line == "Extensions" ||
           line == "USB" || line == "PIN";
}

std::vector<std::string> split_blocks(const std::string& text) {
    std::vector<std::string> blocks;
    std::size_t start = 0;
    while (start < text.size()) {
        const auto gap = text.find("\n\n", start);
        if (gap == std::string::npos) {
            blocks.push_back(text.substr(start));
            break;
        }
        if (gap > start) {
            blocks.push_back(text.substr(start, gap - start));
        }
        start = gap + 2;
    }
    return blocks;
}

std::vector<std::string> split_lines(const std::string& text) {
    std::vector<std::string> lines;
    std::size_t start = 0;
    while (start < text.size()) {
        const auto nl = text.find('\n', start);
        if (nl == std::string::npos) {
            lines.push_back(text.substr(start));
            break;
        }
        lines.push_back(text.substr(start, nl - start));
        start = nl + 1;
    }
    return lines;
}

lv_obj_t* make_block(lv_obj_t* parent) {
    auto* block = lv_obj_create(parent);
    lv_obj_remove_style_all(block);
    lv_obj_set_width(block, LV_PCT(100));
    lv_obj_set_height(block, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(block, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(block, 1, 0);
    lv_obj_clear_flag(block, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(block, LV_OBJ_FLAG_CLICKABLE);
    return block;
}

void add_line(lv_obj_t* parent, const char* text, const lv_font_t* font, lv_color_t color) {
    auto* label = lv_label_create(parent);
    lv_label_set_text(label, text);
    lv_obj_set_width(label, LV_PCT(100));
    lv_label_set_long_mode(label, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_color(label, color, 0);
}

} // namespace

KeyDetailScreen::KeyDetailScreen(viewmodel::BaseViewModel& view_model, app::AssetManager& assets)
    : BaseScreen(view_model, assets) {
    init();
}

void KeyDetailScreen::build_content(lv_obj_t* content) {
    name_font_ = font_or(assets().load_standard_font(14), &lv_font_montserrat_14);
    body_font_ = font_or(assets().load_standard_font(12, app::StandardFontWeight::Regular), &lv_font_montserrat_12);
    header_font_ = font_or(assets().load_standard_font(10), &lv_font_montserrat_12);
    status_font_ = font_or(assets().load_standard_font(11), &lv_font_montserrat_12);

    lv_obj_set_flex_flow(content, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(content, 0, 0);

    status_chip_ = lv_obj_create(content);
    lv_obj_remove_style_all(status_chip_);
    lv_obj_set_size(status_chip_, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_style_radius(status_chip_, 4, 0);
    lv_obj_set_style_pad_hor(status_chip_, 6, 0);
    lv_obj_set_style_pad_ver(status_chip_, 1, 0);
    lv_obj_set_style_margin_left(status_chip_, 8, 0);
    lv_obj_set_style_margin_top(status_chip_, 4, 0);
    lv_obj_set_style_margin_bottom(status_chip_, 2, 0);
    lv_obj_clear_flag(status_chip_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(status_chip_, LV_OBJ_FLAG_CLICKABLE);

    status_label_ = lv_label_create(status_chip_);
    lv_label_bind_text(status_label_, view_model().status_subject(), nullptr);
    lv_obj_set_style_text_font(status_label_, status_font_, 0);

    scroll_ = lv_obj_create(content);
    lv_obj_remove_style_all(scroll_);
    lv_obj_set_width(scroll_, LV_PCT(100));
    lv_obj_set_flex_grow(scroll_, 1);
    lv_obj_set_style_min_height(scroll_, 0, 0);
    lv_obj_set_scroll_dir(scroll_, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(scroll_, LV_SCROLLBAR_MODE_AUTO);
    lv_obj_remove_flag(scroll_, LV_OBJ_FLAG_SCROLL_ELASTIC);
    lv_obj_set_flex_flow(scroll_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(scroll_, 6, 0);
    lv_obj_set_style_pad_left(scroll_, 8, 0);
    lv_obj_set_style_pad_right(scroll_, 12, 0);
    lv_obj_set_style_pad_top(scroll_, 2, 0);
    lv_obj_set_style_pad_bottom(scroll_, 4, 0);
    lv_obj_set_style_bg_opa(scroll_, LV_OPA_COVER, LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_color(scroll_, lv_color_hex(0x888888), LV_PART_SCROLLBAR);
    lv_obj_set_style_width(scroll_, 4, LV_PART_SCROLLBAR);
    lv_obj_set_style_radius(scroll_, 2, LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_opa(scroll_, LV_OPA_TRANSP, 0);

    reactive::observe_obj(scroll_, view_model().detail_scroll_subject(), scroll_changed_cb, this);
    reactive::observe_obj(scroll_, view_model().detail_subject(), detail_changed_cb, this);
    reactive::observe_obj(content, view_model().dark_mode_subject(), theme_changed_cb, this);
    reactive::observe_obj(content, view_model().accent_subject(), theme_changed_cb, this);
    reactive::observe_obj(status_chip_, view_model().status_subject(), status_changed_cb, this);

    pin_card_ = lv_obj_create(content);
    lv_obj_remove_style_all(pin_card_);
    lv_obj_set_width(pin_card_, LV_PCT(100));
    lv_obj_set_height(pin_card_, 48);
    lv_obj_set_style_margin_left(pin_card_, 8, 0);
    lv_obj_set_style_margin_right(pin_card_, 8, 0);
    lv_obj_set_style_margin_top(pin_card_, 8, 0);
    lv_obj_set_style_radius(pin_card_, 8, 0);
    lv_obj_set_style_border_width(pin_card_, 1, 0);
    lv_obj_set_flex_flow(pin_card_, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(pin_card_, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(pin_card_, 6, 0);
    lv_obj_add_flag(pin_card_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(pin_card_, LV_OBJ_FLAG_SCROLLABLE);

    pin_caption_ = lv_label_create(pin_card_);
    lv_obj_set_style_text_font(pin_caption_, status_font_, 0);

    for (auto& pip : pin_pips_) {
        pip = lv_obj_create(pin_card_);
        lv_obj_remove_style_all(pip);
        lv_obj_set_size(pip, 10, 10);
        lv_obj_set_style_radius(pip, LV_RADIUS_CIRCLE, 0);
        lv_obj_add_flag(pip, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(pip, LV_OBJ_FLAG_SCROLLABLE);
    }

    pin_count_ = lv_label_create(pin_card_);
    lv_obj_set_style_text_font(pin_count_, header_font_, 0);
    lv_obj_add_flag(pin_count_, LV_OBJ_FLAG_HIDDEN);

    reactive::observe_obj(pin_card_, view_model().key_pin_length_subject(), pin_changed_cb, this);
    reactive::observe_obj(pin_card_, view_model().status_subject(), pin_changed_cb, this);
    reactive::observe_obj(pin_card_, view_model().dark_mode_subject(), pin_changed_cb, this);
    reactive::observe_obj(pin_card_, view_model().accent_subject(), pin_changed_cb, this);
    paint_pin();
}

void KeyDetailScreen::paint_status() {
    if (!status_chip_ || !status_label_) {
        return;
    }
    const char* raw = lv_subject_get_string(view_model().status_subject());
    const std::string status = raw ? raw : "";
    const auto colors = view::palette(view_model().is_dark_mode(), view_model().accent());
    lv_color_t color = colors.error;
    if (status.find("OK") != std::string::npos || status == "PIN set" || status == "PIN changed") {
        color = colors.success;
    } else if (status.find("Probing") != std::string::npos || status == "Insert a USB key" ||
               status == "Touch the key" || status == "Current PIN" || status == "New PIN" ||
               status == "Repeat new PIN") {
        color = colors.primary;
    }
    lv_obj_set_style_bg_color(status_chip_, color, 0);
    lv_obj_set_style_bg_opa(status_chip_, LV_OPA_20, 0);
    lv_obj_set_style_text_color(status_label_, color, 0);
}

void KeyDetailScreen::paint_pin() {
    if (!pin_card_ || !scroll_) {
        return;
    }
    const int length = lv_subject_get_int(view_model().key_pin_length_subject());
    const bool entering = length >= 0;
    if (entering) {
        lv_obj_add_flag(scroll_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(pin_card_, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_remove_flag(scroll_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(pin_card_, LV_OBJ_FLAG_HIDDEN);
        return;
    }

    const auto colors = view::palette(view_model().is_dark_mode(), view_model().accent());
    const char* status = lv_subject_get_string(view_model().status_subject());
    const char* caption = "PIN";
    if (status && status[0] != '\0') {
        caption = status;
    }
    lv_obj_set_style_bg_color(pin_card_, colors.button, 0);
    lv_obj_set_style_bg_opa(pin_card_, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(pin_card_, colors.primary, 0);
    lv_label_set_text(pin_caption_, caption);
    lv_obj_set_style_text_color(pin_caption_, colors.text, 0);

    constexpr int kVisible = static_cast<int>(sizeof(pin_pips_) / sizeof(pin_pips_[0]));
    for (int i = 0; i < kVisible; ++i) {
        auto* pip = pin_pips_[static_cast<size_t>(i)];
        if (length > 0 && i < length) {
            lv_obj_remove_flag(pip, LV_OBJ_FLAG_HIDDEN);
            lv_obj_set_style_bg_color(pip, colors.primary, 0);
            lv_obj_set_style_bg_opa(pip, LV_OPA_COVER, 0);
        } else {
            lv_obj_add_flag(pip, LV_OBJ_FLAG_HIDDEN);
        }
    }
    if (length > kVisible) {
        lv_obj_remove_flag(pin_count_, LV_OBJ_FLAG_HIDDEN);
        lv_label_set_text_fmt(pin_count_, "%d", length);
        lv_obj_set_style_text_color(pin_count_, colors.primary, 0);
    } else {
        lv_obj_add_flag(pin_count_, LV_OBJ_FLAG_HIDDEN);
    }
}

void KeyDetailScreen::pin_changed_cb(lv_observer_t* observer, lv_subject_t*) {
    auto* screen = static_cast<KeyDetailScreen*>(lv_observer_get_user_data(observer));
    if (screen) {
        screen->paint_pin();
    }
}

void KeyDetailScreen::rebuild_detail(bool reset_scroll) {
    if (!scroll_) {
        return;
    }
    const int32_t keep_y = reset_scroll ? 0 : lv_obj_get_scroll_y(scroll_);
    while (lv_obj_get_child_count(scroll_) > 0) {
        lv_obj_delete(lv_obj_get_child(scroll_, 0));
    }

    const char* raw = lv_subject_get_string(view_model().detail_subject());
    const auto colors = view::palette(view_model().is_dark_mode(), view_model().accent());
    const auto blocks = split_blocks(raw ? raw : "");
    for (const auto& block : blocks) {
        const auto lines = split_lines(block);
        if (lines.empty()) {
            continue;
        }
        auto* group = make_block(scroll_);
        if (is_section_title(lines.front())) {
            add_line(group, lines.front().c_str(), header_font_, colors.primary);
            if (lines.front() == "Options") {
                for (std::size_t i = 1; i < lines.size(); ++i) {
                    const bool on = lines[i].size() >= 4 && lines[i].compare(lines[i].size() - 4, 4, ": on") == 0;
                    const bool off = lines[i].size() >= 5 && lines[i].compare(lines[i].size() - 5, 5, ": off") == 0;
                    lv_color_t color = colors.text;
                    if (on) {
                        color = colors.success;
                    } else if (off) {
                        color = colors.text_disabled;
                    }
                    add_line(group, lines[i].c_str(), body_font_, color);
                }
            } else {
                std::string body;
                for (std::size_t i = 1; i < lines.size(); ++i) {
                    if (i > 1) {
                        body.push_back('\n');
                    }
                    body += lines[i];
                }
                if (!body.empty()) {
                    add_line(group, body.c_str(), body_font_, colors.text);
                }
            }
        } else {
            add_line(group, lines.front().c_str(), name_font_, colors.text);
            if (lines.size() > 1) {
                std::string meta;
                for (std::size_t i = 1; i < lines.size(); ++i) {
                    if (i > 1) {
                        meta.push_back('\n');
                    }
                    meta += lines[i];
                }
                add_line(group, meta.c_str(), body_font_, colors.text_disabled);
            }
        }
    }

    lv_obj_update_layout(scroll_);
    int32_t max_y = lv_obj_get_scroll_y(scroll_) + lv_obj_get_scroll_bottom(scroll_);
    if (max_y < 0) {
        max_y = 0;
    }
    int32_t y = keep_y;
    if (y < 0) {
        y = 0;
    }
    if (y > max_y) {
        y = max_y;
    }
    lv_obj_scroll_to_y(scroll_, y, LV_ANIM_OFF);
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
    if (screen) {
        screen->rebuild_detail(true);
    }
}

void KeyDetailScreen::theme_changed_cb(lv_observer_t* observer, lv_subject_t* subject) {
    LV_UNUSED(subject);
    auto* screen = static_cast<KeyDetailScreen*>(lv_observer_get_user_data(observer));
    if (!screen) {
        return;
    }
    screen->rebuild_detail(false);
    screen->paint_status();
}

void KeyDetailScreen::status_changed_cb(lv_observer_t* observer, lv_subject_t* subject) {
    LV_UNUSED(subject);
    auto* screen = static_cast<KeyDetailScreen*>(lv_observer_get_user_data(observer));
    if (screen) {
        screen->paint_status();
    }
}

} // namespace screen
