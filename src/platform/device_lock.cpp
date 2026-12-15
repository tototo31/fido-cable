/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#include "device_lock.h"

#include "linux_input.h"

#include "lvgl.h"

#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>

#if !USE_DESKTOP
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <linux/fb.h>
#include <sys/ioctl.h>
#include <unistd.h>
#endif

namespace platform {

#if USE_DESKTOP

void start_device_lock() {}
void stop_device_lock() {}
bool device_lock_screen_off() {
    return false;
}
bool device_lock_filter_key(uint32_t, bool) {
    return false;
}

#else

namespace {

constexpr uint32_t kHoldHintMs = 500;
constexpr uint32_t kLockHoldMs = 3000;
constexpr uint32_t kVisibleLockMs = 10000;
constexpr int32_t kHintBarHeight = 20;
constexpr const char* kBacklightPath = "/sys/class/backlight/backlight/brightness";
constexpr const char* kPackagedWallpaper = "/usr/share/APPLaunch/share/images/lockscreen.png";

enum class Phase { Awake, Black, AskTab, AskEnter };

Phase phase = Phase::Awake;
lv_timer_t* timer = nullptr;
lv_obj_t* overlay = nullptr;
lv_obj_t* wallpaper = nullptr;
lv_obj_t* hint = nullptr;
uint32_t last_activity = 0;
uint32_t lock_activity = 0;
uint32_t dark_time_ms = 60 * 1000;
bool tab_down = false;
uint32_t tab_since = 0;
bool hold_hint_visible = false;
int saved_backlight = -1;
bool panel_blanked = false;

std::string config_text(const char* relative_path) {
    const char* home = std::getenv("HOME");
    if (!home || home[0] == '\0') {
        return {};
    }
    std::ifstream input(std::string(home) + relative_path);
    if (!input) {
        return {};
    }
    std::ostringstream buffer;
    buffer << input.rdbuf();
    return buffer.str();
}

int json_int_after(const std::string& text, const char* key, int fallback) {
    const auto token = std::string("\"") + key + "\"";
    const auto key_at = text.find(token);
    if (key_at == std::string::npos) {
        return fallback;
    }
    const auto colon = text.find(':', key_at + token.size());
    if (colon == std::string::npos) {
        return fallback;
    }
    char* end = nullptr;
    const long value = std::strtol(text.c_str() + colon + 1, &end, 10);
    if (end == text.c_str() + colon + 1) {
        return fallback;
    }
    return static_cast<int>(value);
}

int allowed_dark_time(int seconds) {
    switch (seconds) {
        case 0:
        case 10:
        case 30:
        case 60:
        case 300:
            return seconds;
        default:
            return 30;
    }
}

std::string wallpaper_path() {
    const auto text = config_text("/.config/APPLaunch/config.json");
    const auto token = std::string("\"lockscreen_wallpaper\"");
    const auto key_at = text.find(token);
    if (key_at != std::string::npos) {
        const auto colon = text.find(':', key_at + token.size());
        const auto open = colon == std::string::npos ? std::string::npos : text.find('"', colon + 1);
        if (open != std::string::npos) {
            std::string path;
            for (size_t index = open + 1; index < text.size() && text[index] != '"'; ++index) {
                if (text[index] == '\\' && index + 1 < text.size()) {
                    ++index;
                }
                path.push_back(text[index]);
            }
            if (!path.empty() && access(path.c_str(), R_OK) == 0) {
                return path;
            }
        }
    }
    return kPackagedWallpaper;
}

int read_backlight() {
    std::ifstream input(kBacklightPath);
    int value = -1;
    if (input) {
        input >> value;
    }
    return value;
}

void write_backlight(int value) {
    if (value < 0) {
        return;
    }
    std::ofstream output(kBacklightPath);
    if (output) {
        output << value;
    }
}

void blank_panel(bool blank) {
    if (panel_blanked == blank) {
        return;
    }
#ifndef APP_FRAMEBUFFER_DEVICE
#define APP_FRAMEBUFFER_DEVICE "/dev/fb0"
#endif
    const int fd = open(APP_FRAMEBUFFER_DEVICE, O_RDWR | O_CLOEXEC);
    if (fd < 0) {
        LV_LOG_WARN("lock screen could not open %s: %s", APP_FRAMEBUFFER_DEVICE, strerror(errno));
        return;
    }
    const int mode = blank ? FB_BLANK_POWERDOWN : FB_BLANK_UNBLANK;
    if (ioctl(fd, FBIOBLANK, mode) == 0) {
        panel_blanked = blank;
    } else {
        LV_LOG_WARN("FBIOBLANK %s failed: %s", blank ? "off" : "on", strerror(errno));
    }
    close(fd);
}

void suspend_backlight() {
    if (saved_backlight >= 0) {
        write_backlight(0);
        return;
    }
    int current = read_backlight();
    if (current <= 0) {
        const auto text = config_text("/.config/cardputerzero/config.json");
        current = json_int_after(text, "brightness", 80);
        if (current < 1) {
            current = 1;
        } else if (current > 100) {
            current = 100;
        }
    }
    saved_backlight = current;
    write_backlight(0);
}

void restore_backlight() {
    blank_panel(false);
    if (saved_backlight < 0) {
        return;
    }
    const int value = saved_backlight;
    saved_backlight = -1;
    write_backlight(value);
}

void refresh_display() {
    if (auto* display = lv_display_get_default()) {
        lv_refr_now(display);
    }
}

void hide_hint() {
    hold_hint_visible = false;
    if (hint) {
        lv_obj_add_flag(hint, LV_OBJ_FLAG_HIDDEN);
    }
}

void show_hint(const char* text) {
    if (!hint || !text) {
        return;
    }
    lv_label_set_text(hint, text);
    lv_obj_set_size(hint, LV_SIZE_CONTENT, kHintBarHeight);
    lv_obj_set_pos(hint, 0, 0);
    lv_obj_move_foreground(hint);
    lv_obj_clear_flag(hint, LV_OBJ_FLAG_HIDDEN);
    hold_hint_visible = true;
}

void ensure_widgets() {
    if (overlay) {
        return;
    }
    auto* parent = lv_layer_top();
    if (!parent) {
        return;
    }

    overlay = lv_obj_create(parent);
    lv_obj_remove_style_all(overlay);
    lv_obj_set_style_bg_color(overlay, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(overlay, LV_OPA_COVER, 0);
    lv_obj_clear_flag(overlay, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(overlay, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(overlay, LV_OBJ_FLAG_IGNORE_LAYOUT);
    lv_obj_add_flag(overlay, LV_OBJ_FLAG_HIDDEN);

    wallpaper = lv_image_create(overlay);
    const auto path = wallpaper_path();
    if (access(path.c_str(), R_OK) == 0) {
        static std::string source;
        source = std::string("A:") + path;
        lv_image_set_src(wallpaper, source.c_str());
    }
    lv_obj_align(wallpaper, LV_ALIGN_TOP_LEFT, 0, 0);
    lv_obj_add_flag(wallpaper, LV_OBJ_FLAG_HIDDEN);

    hint = lv_label_create(parent);
    lv_obj_remove_style_all(hint);
    lv_label_set_long_mode(hint, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_bg_color(hint, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(hint, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_left(hint, 5, 0);
    lv_obj_set_style_pad_top(hint, 2, 0);
    lv_obj_set_style_text_color(hint, lv_color_hex(0xCCAA00), 0);
    lv_obj_set_style_text_font(hint, &lv_font_montserrat_14, 0);
    lv_obj_add_flag(hint, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(hint, LV_OBJ_FLAG_IGNORE_LAYOUT);
}

void show_black() {
    ensure_widgets();
    if (!overlay) {
        return;
    }
    auto* display = lv_display_get_default();
    const int32_t width = display ? lv_display_get_horizontal_resolution(display) : 320;
    const int32_t height = display ? lv_display_get_vertical_resolution(display) : 170;
    lv_obj_set_pos(overlay, 0, 0);
    lv_obj_set_size(overlay, width, height);
    if (wallpaper) {
        lv_obj_add_flag(wallpaper, LV_OBJ_FLAG_HIDDEN);
    }
    hide_hint();
    lv_obj_move_foreground(overlay);
    lv_obj_clear_flag(overlay, LV_OBJ_FLAG_HIDDEN);
    refresh_display();
    suspend_backlight();
    blank_panel(true);
}

void show_lock_panel(const char* text) {
    ensure_widgets();
    if (!overlay) {
        return;
    }
    blank_panel(false);
    restore_backlight();
    auto* display = lv_display_get_default();
    const int32_t width = display ? lv_display_get_horizontal_resolution(display) : 320;
    const int32_t height = display ? lv_display_get_vertical_resolution(display) : 170;
    const int32_t top = height > kHintBarHeight ? kHintBarHeight : 0;
    lv_obj_set_pos(overlay, 0, top);
    lv_obj_set_size(overlay, width, height - top);
    if (wallpaper) {
        lv_obj_clear_flag(wallpaper, LV_OBJ_FLAG_HIDDEN);
    }
    lv_obj_move_foreground(overlay);
    lv_obj_clear_flag(overlay, LV_OBJ_FLAG_HIDDEN);
    show_hint(text);
    refresh_display();
}

void enter_lock() {
    phase = Phase::Black;
    tab_down = false;
    lock_activity = lv_tick_get();
    show_black();
}

void unlock() {
    phase = Phase::Awake;
    tab_down = false;
    last_activity = lv_tick_get();
    hide_hint();
    if (overlay) {
        lv_obj_add_flag(overlay, LV_OBJ_FLAG_HIDDEN);
    }
    if (auto* screen = lv_screen_active()) {
        lv_obj_invalidate(screen);
    }
    restore_backlight();
    refresh_display();
}

void clear_tab_hold() {
    tab_down = false;
    if (phase == Phase::Awake && hold_hint_visible) {
        hide_hint();
    }
}

bool handle_locked_key(uint32_t key, bool pressed) {
    if (!pressed) {
        return true;
    }
    lock_activity = lv_tick_get();
    if (phase == Phase::Black) {
        phase = Phase::AskTab;
        show_lock_panel("Press TAB to unlock");
        return true;
    }
    if (phase == Phase::AskTab) {
        if (key == LV_KEY_ESC) {
            phase = Phase::Black;
            show_black();
        } else if (key == kKeyTab) {
            phase = Phase::AskEnter;
            show_lock_panel("Press ENTER to unlock");
        }
        return true;
    }
    if (phase == Phase::AskEnter) {
        if (key == LV_KEY_ENTER) {
            unlock();
        } else if (key == LV_KEY_ESC) {
            phase = Phase::Black;
            show_black();
        } else {
            phase = Phase::AskTab;
            show_lock_panel("Press TAB to unlock");
        }
    }
    return true;
}

void timer_cb(lv_timer_t*) {
    if (phase != Phase::Awake) {
        if (phase != Phase::Black && lv_tick_elaps(lock_activity) >= kVisibleLockMs) {
            phase = Phase::Black;
            show_black();
        }
        return;
    }

    if (tab_down) {
        const uint32_t held = lv_tick_elaps(tab_since);
        if (!hold_hint_visible && held >= kHoldHintMs) {
            show_hint("Hold TAB for 3s to lock");
        }
        if (held >= kLockHoldMs) {
            enter_lock();
        }
        return;
    }

    if (dark_time_ms > 0 && lv_tick_elaps(last_activity) >= dark_time_ms) {
        enter_lock();
    }
}

} // namespace

void start_device_lock() {
    if (timer) {
        return;
    }
    const auto text = config_text("/.config/cardputerzero/config.json");
    dark_time_ms = static_cast<uint32_t>(allowed_dark_time(json_int_after(text, "dark_time", 30))) * 1000U;
    last_activity = lv_tick_get();
    phase = Phase::Awake;
    timer = lv_timer_create(timer_cb, 100, nullptr);
}

void stop_device_lock() {
    if (timer) {
        lv_timer_delete(timer);
        timer = nullptr;
    }
    unlock();
    if (hint) {
        lv_obj_delete(hint);
        hint = nullptr;
    }
    if (overlay) {
        lv_obj_delete(overlay);
        overlay = nullptr;
        wallpaper = nullptr;
    }
}

bool device_lock_screen_off() {
    return phase == Phase::Black;
}

bool device_lock_filter_key(uint32_t key, bool pressed) {
    if (phase != Phase::Awake) {
        return handle_locked_key(key, pressed);
    }

    last_activity = lv_tick_get();
    if (!pressed) {
        if (key == kKeyTab) {
            clear_tab_hold();
        }
        return false;
    }

    if (key == kKeyTab) {
        if (!tab_down) {
            tab_down = true;
            tab_since = lv_tick_get();
        }
        return false;
    }

    clear_tab_hold();
    return false;
}

#endif

} // namespace platform
