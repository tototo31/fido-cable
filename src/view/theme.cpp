/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#include "theme.h"

#include "ui_const.h"

namespace view {
namespace {

struct AccentPair {
    uint32_t light;
    uint32_t dark;
};

// Light values stay dark enough for white text. Dark values stay light enough for dark text.
constexpr AccentPair kAccents[kAccentCount] = {
    {0x18a058, 0x63e2b7},
    {0x2080f0, 0x70c0e8},
    {0x7c3aed, 0xc4b5fd},
    {0xc2410c, 0xfdba74},
    {0x0f766e, 0x5eead4},
    {0xbe185d, 0xf9a8d4},
};

int normalize_accent(int accent) {
    if (accent < 0) {
        return 0;
    }
    return accent % kAccentCount;
}

} // namespace

ThemePalette palette(bool dark_mode, int accent) {
    const auto pair = kAccents[normalize_accent(accent)];
    const auto primary = lv_color_hex(dark_mode ? pair.dark : pair.light);
    if (dark_mode) {
        return {
            lv_color_hex(color::dark::kBody),
            lv_color_hex(color::dark::kCard),
            lv_color_hex(color::dark::kAction),
            lv_color_hex(color::dark::kButton),
            lv_color_hex(color::dark::kBorder),
            lv_color_hex(color::dark::kTextPrimary),
            lv_color_hex(color::dark::kTextDisabled),
            primary,
            lv_color_hex(color::dark::kInfo),
            lv_color_hex(color::dark::kSuccess),
            lv_color_hex(color::dark::kWarning),
            lv_color_hex(color::dark::kError),
        };
    }

    return {
        lv_color_hex(color::light::kBody),
        lv_color_hex(color::light::kCard),
        lv_color_hex(color::light::kAction),
        lv_color_hex(color::light::kButton),
        lv_color_hex(color::light::kBorder),
        lv_color_hex(color::light::kTextPrimary),
        lv_color_hex(color::light::kTextDisabled),
        primary,
        lv_color_hex(color::light::kInfo),
        lv_color_hex(color::light::kSuccess),
        lv_color_hex(color::light::kWarning),
        lv_color_hex(color::light::kError),
    };
}

void apply_lvgl_theme(lv_display_t* display, bool dark_mode, const lv_font_t* font, int accent) {
    if (!display) {
        return;
    }

    const auto colors = palette(dark_mode, accent);
    lv_theme_t* theme = lv_theme_default_init(display, colors.primary, colors.info, dark_mode, font);
    lv_display_set_theme(display, theme);
}

} // namespace view
