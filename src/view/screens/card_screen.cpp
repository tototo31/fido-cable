#include "card_screen.h"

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
    return line == "ATR";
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

CardScreen::CardScreen(viewmodel::BaseViewModel& view_model, app::AssetManager& assets)
    : BaseScreen(view_model, assets) {
    init();
}

void CardScreen::build_content(lv_obj_t* content) {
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
    lv_obj_set_style_text_font(status_label_, status_font_, 0);

    scroll_ = lv_obj_create(content);
    lv_obj_remove_style_all(scroll_);
    lv_obj_set_width(scroll_, LV_PCT(100));
    lv_obj_set_flex_grow(scroll_, 1);
    lv_obj_set_style_min_height(scroll_, 0, 0);
    lv_obj_set_scroll_dir(scroll_, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(scroll_, LV_SCROLLBAR_MODE_AUTO);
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

    reactive::observe_obj(scroll_, view_model().card_scroll_subject(), scroll_changed_cb, this);
    reactive::observe_obj(scroll_, view_model().card_detail_subject(), detail_changed_cb, this);
    reactive::observe_obj(content, view_model().dark_mode_subject(), theme_changed_cb, this);
    reactive::observe_obj(content, view_model().accent_subject(), theme_changed_cb, this);
}

void CardScreen::rebuild_detail(bool reset_scroll) {
    if (!scroll_ || !status_label_ || !status_chip_) {
        return;
    }
    const int32_t keep_y = reset_scroll ? 0 : lv_obj_get_scroll_y(scroll_);
    while (lv_obj_get_child_count(scroll_) > 0) {
        lv_obj_delete(lv_obj_get_child(scroll_, 0));
    }

    const char* raw = lv_subject_get_string(view_model().card_detail_subject());
    const std::string text = raw ? raw : "";
    std::string status = text;
    std::string body;
    const auto gap = text.find("\n\n");
    if (gap != std::string::npos) {
        status = text.substr(0, gap);
        body = text.substr(gap + 2);
    } else {
        const auto nl = text.find('\n');
        if (nl != std::string::npos) {
            status = text.substr(0, nl);
            body = text.substr(nl + 1);
        }
    }

    const auto colors = view::palette(view_model().is_dark_mode(), view_model().accent());
    lv_color_t chip = colors.error;
    bool error_body = true;
    if (status == "Card read") {
        chip = colors.success;
        error_body = false;
    } else if (status.find("Reading") != std::string::npos) {
        chip = colors.primary;
        error_body = false;
    }
    lv_label_set_text(status_label_, status.empty() ? "Card" : status.c_str());
    lv_obj_set_style_bg_color(status_chip_, chip, 0);
    lv_obj_set_style_bg_opa(status_chip_, LV_OPA_20, 0);
    lv_obj_set_style_text_color(status_label_, chip, 0);

    const auto blocks = split_blocks(body);
    for (const auto& block : blocks) {
        const auto lines = split_lines(block);
        if (lines.empty()) {
            continue;
        }
        auto* group = make_block(scroll_);
        if (is_section_title(lines.front())) {
            add_line(group, lines.front().c_str(), header_font_, colors.primary);
            std::string section;
            for (std::size_t i = 1; i < lines.size(); ++i) {
                if (i > 1) {
                    section.push_back('\n');
                }
                section += lines[i];
            }
            if (!section.empty()) {
                add_line(group, section.c_str(), body_font_, colors.text);
            }
        } else if (error_body) {
            add_line(group, block.c_str(), body_font_, colors.error);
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
    if (reset_scroll) {
        lv_obj_scroll_to_y(scroll_, 0, LV_ANIM_OFF);
        return;
    }
    lv_obj_scroll_to_y(scroll_, keep_y, LV_ANIM_OFF);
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
    // X moves down the text. scroll_by treats a positive dy as the other direction.
    const int32_t step = current > previous ? -28 : 28;
    lv_obj_scroll_by(screen->scroll_, 0, step, LV_ANIM_OFF);
}

void CardScreen::detail_changed_cb(lv_observer_t* observer, lv_subject_t* subject) {
    LV_UNUSED(subject);
    auto* screen = static_cast<CardScreen*>(lv_observer_get_user_data(observer));
    if (screen) {
        screen->rebuild_detail(true);
    }
}

void CardScreen::theme_changed_cb(lv_observer_t* observer, lv_subject_t* subject) {
    LV_UNUSED(subject);
    auto* screen = static_cast<CardScreen*>(lv_observer_get_user_data(observer));
    if (screen) {
        screen->rebuild_detail(false);
    }
}

} // namespace screen
