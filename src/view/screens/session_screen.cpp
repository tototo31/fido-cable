#include "session_screen.h"

#include "asset_manager.h"
#include "bindings.h"
#include "theme.h"
#include "types.h"

#include <cstring>

namespace screen {
namespace {

constexpr int kSteps = 5;
constexpr int kVisiblePips = 8;
constexpr lv_coord_t kTrackX = 28;
constexpr lv_coord_t kTrackW = 264;
constexpr lv_coord_t kTrackY = 34;
constexpr lv_coord_t kDot = 14;

const char* kStepNames[kSteps] = {"Phone", "Link", "Tunnel", "Key", "Done"};

lv_coord_t dot_x(int index) {
    const lv_coord_t center = kTrackX + (kTrackW * index) / (kSteps - 1);
    return center - kDot / 2;
}

} // namespace

SessionScreen::SessionScreen(viewmodel::BaseViewModel& view_model, app::AssetManager& assets)
    : BaseScreen(view_model, assets) {
    init();
}

void SessionScreen::build_content(lv_obj_t* content) {
    const lv_font_t* badge_font = assets().load_standard_font(11);
    const lv_font_t* caption_font = assets().load_standard_font(10, app::StandardFontWeight::Regular);
    const lv_font_t* status_font = assets().load_standard_font(12, app::StandardFontWeight::Regular);
    if (!badge_font) {
        badge_font = &lv_font_montserrat_12;
    }
    if (!caption_font) {
        caption_font = &lv_font_montserrat_10;
    }
    if (!status_font) {
        status_font = &lv_font_montserrat_12;
    }

    flow_badge_ = lv_label_create(content);
    lv_obj_set_style_text_font(flow_badge_, badge_font, 0);
    lv_obj_set_style_radius(flow_badge_, 4, 0);
    lv_obj_set_style_pad_hor(flow_badge_, 6, 0);
    lv_obj_set_style_pad_ver(flow_badge_, 1, 0);
    lv_obj_align(flow_badge_, LV_ALIGN_TOP_LEFT, 8, 2);

    state_label_ = lv_label_create(content);
    lv_obj_set_style_text_font(state_label_, badge_font, 0);
    lv_obj_align(state_label_, LV_ALIGN_TOP_RIGHT, -8, 4);

    track_ = lv_obj_create(content);
    lv_obj_remove_style_all(track_);
    lv_obj_set_size(track_, kTrackW, 3);
    lv_obj_set_pos(track_, kTrackX, kTrackY);
    lv_obj_set_style_radius(track_, LV_RADIUS_CIRCLE, 0);
    lv_obj_clear_flag(track_, LV_OBJ_FLAG_SCROLLABLE);

    track_fill_ = lv_obj_create(content);
    lv_obj_remove_style_all(track_fill_);
    lv_obj_set_size(track_fill_, 0, 3);
    lv_obj_set_pos(track_fill_, kTrackX, kTrackY);
    lv_obj_set_style_radius(track_fill_, LV_RADIUS_CIRCLE, 0);
    lv_obj_clear_flag(track_fill_, LV_OBJ_FLAG_SCROLLABLE);

    for (int i = 0; i < kSteps; ++i) {
        auto* dot = lv_obj_create(content);
        lv_obj_remove_style_all(dot);
        lv_obj_set_size(dot, kDot, kDot);
        lv_obj_set_pos(dot, dot_x(i), kTrackY - (kDot / 2) + 1);
        lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_border_width(dot, 2, 0);
        lv_obj_clear_flag(dot, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_clear_flag(dot, LV_OBJ_FLAG_CLICKABLE);
        dots_[static_cast<size_t>(i)] = dot;

        auto* caption = lv_label_create(content);
        lv_label_set_text(caption, kStepNames[i]);
        lv_obj_set_width(caption, 58);
        lv_obj_set_style_text_font(caption, caption_font, 0);
        lv_obj_set_style_text_align(caption, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_align_to(caption, dot, LV_ALIGN_OUT_BOTTOM_MID, 0, 2);
        captions_[static_cast<size_t>(i)] = caption;
    }

    status_ = lv_label_create(content);
    lv_obj_set_size(status_, 300, 34);
    lv_obj_set_style_text_font(status_, status_font, 0);
    lv_obj_set_style_text_align(status_, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(status_, LV_LABEL_LONG_DOT);
    lv_obj_align(status_, LV_ALIGN_BOTTOM_MID, 0, -4);

    pin_card_ = lv_obj_create(content);
    lv_obj_remove_style_all(pin_card_);
    lv_obj_set_size(pin_card_, 280, 36);
    lv_obj_align(pin_card_, LV_ALIGN_BOTTOM_MID, 0, -2);
    lv_obj_set_style_radius(pin_card_, 8, 0);
    lv_obj_set_style_border_width(pin_card_, 1, 0);
    lv_obj_set_flex_flow(pin_card_, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(pin_card_, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(pin_card_, 6, 0);
    lv_obj_clear_flag(pin_card_, LV_OBJ_FLAG_SCROLLABLE);

    pin_caption_ = lv_label_create(pin_card_);
    lv_obj_set_style_text_font(pin_caption_, status_font, 0);

    for (auto& pip : pin_pips_) {
        pip = lv_obj_create(pin_card_);
        lv_obj_remove_style_all(pip);
        lv_obj_set_size(pip, 10, 10);
        lv_obj_set_style_radius(pip, LV_RADIUS_CIRCLE, 0);
        lv_obj_clear_flag(pip, LV_OBJ_FLAG_SCROLLABLE);
    }

    pin_count_ = lv_label_create(pin_card_);
    lv_obj_set_style_text_font(pin_count_, badge_font, 0);

    reactive::observe_obj(content, view_model().session_status_subject(), refresh_cb, this);
    reactive::observe_obj(content, view_model().session_state_subject(), refresh_cb, this);
    reactive::observe_obj(content, view_model().session_phase_subject(), refresh_cb, this);
    reactive::observe_obj(content, view_model().session_pin_length_subject(), refresh_cb, this);
    reactive::observe_obj(content, view_model().dark_mode_subject(), refresh_cb, this);
    reactive::observe_obj(content, view_model().accent_subject(), refresh_cb, this);
}

void SessionScreen::refresh_cb(lv_observer_t* observer, lv_subject_t*) {
    auto* screen = static_cast<SessionScreen*>(lv_observer_get_user_data(observer));
    if (screen) {
        screen->refresh();
    }
}

void SessionScreen::refresh() {
    if (!flow_badge_ || !status_ || !pin_card_) {
        return;
    }

    const auto colors = view::palette(view_model().is_dark_mode(), view_model().accent());
    const auto state = static_cast<fido::CableState>(lv_subject_get_int(view_model().session_state_subject()));
    const int phase = lv_subject_get_int(view_model().session_phase_subject());
    const int pin_length = lv_subject_get_int(view_model().session_pin_length_subject());
    const bool failed = state == fido::CableState::Failed;
    const bool done = state == fido::CableState::Completed;
    const bool idle = state == fido::CableState::Idle;

    const char* flow = "Passkey";
    if (view_model().model().has_qr()) {
        flow = fido::flow_hint_label(view_model().model().qr_payload().flow);
    }
    lv_label_set_text(flow_badge_, flow);
    lv_obj_set_style_bg_color(flow_badge_, colors.primary, 0);
    lv_obj_set_style_bg_opa(flow_badge_, LV_OPA_20, 0);
    lv_obj_set_style_text_color(flow_badge_, colors.primary, 0);

    lv_label_set_text(state_label_, fido::cable_state_label(state));
    lv_color_t state_color = colors.primary;
    if (failed) {
        state_color = colors.error;
    } else if (done) {
        state_color = colors.success;
    } else if (idle) {
        state_color = colors.text_disabled;
    }
    lv_obj_set_style_text_color(state_label_, state_color, 0);

    lv_obj_set_style_bg_color(track_, colors.border, 0);
    lv_obj_set_style_bg_opa(track_, LV_OPA_COVER, 0);
    lv_color_t fill = colors.primary;
    if (failed) {
        fill = colors.error;
    } else if (done) {
        fill = colors.success;
    }
    lv_obj_set_style_bg_color(track_fill_, fill, 0);
    lv_obj_set_style_bg_opa(track_fill_, LV_OPA_COVER, 0);
    const int clamped_phase = phase < 0 ? 0 : (phase > kSteps - 1 ? kSteps - 1 : phase);
    const lv_coord_t fill_w = done ? kTrackW : (kTrackW * clamped_phase) / (kSteps - 1);
    lv_obj_set_width(track_fill_, fill_w);

    for (int i = 0; i < kSteps; ++i) {
        auto* dot = dots_[static_cast<size_t>(i)];
        auto* caption = captions_[static_cast<size_t>(i)];
        const bool current_failed = failed && i == clamped_phase;
        const bool reached = done || (!idle && i < clamped_phase) || (!idle && !failed && i == clamped_phase) ||
                             (failed && i < clamped_phase);
        lv_color_t dot_fill = colors.border;
        lv_opa_t dot_opa = LV_OPA_TRANSP;
        lv_color_t ring = colors.text_disabled;
        if (current_failed) {
            dot_fill = colors.error;
            dot_opa = LV_OPA_COVER;
            ring = colors.error;
        } else if (reached) {
            dot_fill = done ? colors.success : colors.primary;
            dot_opa = LV_OPA_COVER;
            ring = dot_fill;
        }
        lv_obj_set_style_bg_color(dot, dot_fill, 0);
        lv_obj_set_style_bg_opa(dot, dot_opa, 0);
        lv_obj_set_style_border_color(dot, ring, 0);
        lv_obj_set_style_border_width(dot, dot_opa == LV_OPA_COVER ? 0 : 2, 0);

        lv_color_t caption_color = colors.text_disabled;
        if (current_failed) {
            caption_color = colors.error;
        } else if (reached) {
            caption_color = done ? colors.success : colors.text;
        }
        if (!idle && !done && !failed && i == clamped_phase) {
            caption_color = colors.primary;
        }
        lv_obj_set_style_text_color(caption, caption_color, 0);
    }

    const bool entering_pin = pin_length >= 0;
    if (entering_pin) {
        lv_obj_add_flag(status_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(pin_card_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_style_bg_color(pin_card_, colors.button, 0);
        lv_obj_set_style_bg_opa(pin_card_, LV_OPA_COVER, 0);
        lv_obj_set_style_border_color(pin_card_, colors.primary, 0);
        const char* session_status = lv_subject_get_string(view_model().session_status_subject());
        const bool pin_rejected = pin_length == 0 && session_status &&
                                  (std::strstr(session_status, "Wrong PIN") ||
                                   std::strstr(session_status, "PIN check failed"));
        lv_obj_set_style_text_color(pin_caption_, pin_rejected ? colors.error : colors.text, 0);
        const char* caption = "Enter key PIN";
        if (pin_length > 0) {
            caption = "PIN";
        } else if (session_status && std::strstr(session_status, "Wrong PIN")) {
            caption = "Wrong PIN";
        } else if (session_status && std::strstr(session_status, "PIN check failed")) {
            caption = "PIN check failed";
        }
        lv_label_set_text(pin_caption_, caption);
        for (int i = 0; i < kVisiblePips; ++i) {
            auto* pip = pin_pips_[static_cast<size_t>(i)];
            if (pin_length > 0 && i < pin_length) {
                lv_obj_remove_flag(pip, LV_OBJ_FLAG_HIDDEN);
                lv_obj_set_style_bg_color(pip, colors.primary, 0);
                lv_obj_set_style_bg_opa(pip, LV_OPA_COVER, 0);
            } else {
                lv_obj_add_flag(pip, LV_OBJ_FLAG_HIDDEN);
            }
        }
        if (pin_length > kVisiblePips) {
            lv_obj_remove_flag(pin_count_, LV_OBJ_FLAG_HIDDEN);
            lv_label_set_text_fmt(pin_count_, "%d", pin_length);
            lv_obj_set_style_text_color(pin_count_, colors.primary, 0);
        } else {
            lv_obj_add_flag(pin_count_, LV_OBJ_FLAG_HIDDEN);
        }
        return;
    }

    lv_obj_add_flag(pin_card_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_remove_flag(status_, LV_OBJ_FLAG_HIDDEN);
    const char* text = lv_subject_get_string(view_model().session_status_subject());
    lv_label_set_text(status_, text && text[0] ? text : fido::cable_state_label(state));
    lv_obj_set_style_text_color(status_, failed ? colors.error : colors.text, 0);
}

} // namespace screen
