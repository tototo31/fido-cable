/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#include "app.h"

#include "application_config.h"
#include "asset_manager.h"
#include "help_popup.h"
#include "logger.h"
#include "linux_input.h"
#include "device_lock.h"
#include "screenshot_service.h"
#include "screen_manager.h"
#include "base_viewmodel.h"
#include "bindings.h"
#include "theme.h"
#include "toast.h"

#include <cstdlib>
#include <filesystem>
#include <memory>
#include <string>

#if USE_DESKTOP
#include "desktop_simulator_frame.h"
#endif

#if !USE_DESKTOP
#if APP_USE_DRM
#include "src/drivers/display/drm/lv_linux_drm.h"
#else
#include "src/drivers/display/fb/lv_linux_fbdev.h"
#endif
#endif

#ifndef APP_FRAMEBUFFER_DEVICE
#define APP_FRAMEBUFFER_DEVICE "/dev/fb0"
#endif

#ifndef APP_DRM_DEVICE
#define APP_DRM_DEVICE "/dev/dri/card0"
#endif

#ifndef APP_DRM_CONNECTOR_ID
#define APP_DRM_CONNECTOR_ID -1
#endif

#ifndef APP_CONFIG_FILE
#define APP_CONFIG_FILE "fido-cable.conf"
#endif

namespace app {
namespace {

void quit_requested_observer(lv_observer_t* observer, lv_subject_t* subject) {
    auto* running = static_cast<bool*>(lv_observer_get_user_data(observer));
    if (running && lv_subject_get_int(subject)) {
        *running = false;
    }
}

struct ThemePersistence {
    std::string config_path;
    bool last_dark_mode;
    int last_accent;
    viewmodel::BaseViewModel* view_model;
    lv_display_t* display;
    const lv_font_t* font;
};

std::string writable_config_path() {
#if USE_DESKTOP
    return APP_CONFIG_FILE;
#else
    if (const char* xdg_config_home = std::getenv("XDG_CONFIG_HOME")) {
        const std::filesystem::path root(xdg_config_home);
        if (!root.empty() && root.is_absolute()) {
            return (root / "fido-cable" / "fido-cable.conf").string();
        }
    }
    if (const char* home = std::getenv("HOME")) {
        const std::filesystem::path root(home);
        if (!root.empty() && root.is_absolute()) {
            return (root / ".config" / "fido-cable" / "fido-cable.conf").string();
        }
    }
    return APP_CONFIG_FILE;
#endif
}

void persist_theme_observer(lv_observer_t* observer, lv_subject_t*) {
    auto* persistence = static_cast<ThemePersistence*>(lv_observer_get_user_data(observer));
    if (!persistence || !persistence->view_model) {
        return;
    }

    const bool dark_mode = persistence->view_model->is_dark_mode();
    const int accent = persistence->view_model->accent();
    view::apply_lvgl_theme(persistence->display,
                           dark_mode,
                           persistence->font ? persistence->font : LV_FONT_DEFAULT,
                           accent);
    if (dark_mode == persistence->last_dark_mode && accent == persistence->last_accent) {
        return;
    }
    persistence->last_dark_mode = dark_mode;
    persistence->last_accent = accent;

    ApplicationConfig config;
    config.dark_mode = dark_mode;
    config.accent = accent;
    std::string error;
    if (save_application_config(persistence->config_path, config, error)) {
        LOG_INFO("saved config: {} (dark_mode={} accent={})",
                 persistence->config_path,
                 config.dark_mode ? "yes" : "no",
                 config.accent);
    } else {
        LOG_WARN("failed to save config {}: {}", persistence->config_path, error);
    }
}

class ShortcutController {
public:
    ShortcutController(viewmodel::BaseViewModel& view_model, AssetManager& assets)
        : view_model_(view_model),
          toast_(std::make_unique<view::widgets::Toast>(lv_layer_top(), view_model, assets)),
          help_popup_(std::make_unique<view::widgets::HelpPopup>(lv_layer_top(), view_model, assets)) {
        toast_->build();
        help_popup_->build();
        prompt_observer_ = reactive::observe_obj(toast_->root(), view_model_.prompt_tick_subject(), prompt_cb, this);
        platform::set_global_key_listener(global_key_listener, this);
        platform::set_key_release_listener(key_release_listener, this);
    }

    ~ShortcutController() {
        if (prompt_observer_) {
            lv_observer_remove(prompt_observer_);
            prompt_observer_ = nullptr;
        }
        if (exit_progress_timer_) {
            lv_timer_delete(exit_progress_timer_);
            exit_progress_timer_ = nullptr;
        }
        platform::clear_key_release_listener(key_release_listener, this);
        platform::clear_global_key_listener(global_key_listener, this);
    }

private:
    bool handle_key(uint32_t key, bool long_pressed) {
        if (key == platform::kKeyPrintScreen) {
            if (!long_pressed) {
                const auto result = platform::screenshot::capture_active_screen();
                if (result.success) {
                    LOG_INFO("screenshot saved: {}", result.path);
                    toast_->show_highlighted("Saved to ",
                                             result.path,
                                             "",
                                             view::widgets::ToastTone::Success,
                                             5200,
                                             true);
                } else {
                    LOG_WARN("screenshot failed: {}", result.error);
                    toast_->show("Screenshot failed: " + result.error,
                                 view::widgets::ToastTone::Error,
                                 3200);
                }
            }
            return true;
        }

        if (key == platform::kKeyHelp) {
            if (!long_pressed) {
                toast_->hide();
                if (help_popup_->visible()) {
                    help_popup_->hide();
                } else {
                    help_popup_->show(view_model_.current_page());
                }
            }
            return true;
        }

        if (help_popup_->visible()) {
            if (key == LV_KEY_ESC && !long_pressed) {
                help_popup_->hide();
            }
            return true;
        }

        const auto page = view_model_.current_page();
        if (page == model::AppPage::Keys && key == '7') {
            if (long_pressed) {
                if (theme_armed_ && !theme_held_) {
                    theme_held_ = true;
                    view_model_.toggle_dark_mode();
                }
            } else {
                theme_armed_ = true;
                theme_held_ = false;
            }
            return true;
        }

        if (!long_pressed) {
            if (page == model::AppPage::Keys) {
                // Cardputer printed arrows are F/Z/X/C; Fn+those emit LV arrow keys.
                if (key == LV_KEY_UP || key == LV_KEY_LEFT || key == 'f' || key == 'F' ||
                    key == 'z' || key == 'Z') {
                    view_model_.select_prev_device();
                    return true;
                }
                if (key == LV_KEY_DOWN || key == LV_KEY_RIGHT || key == 'x' || key == 'X' ||
                    key == 'c' || key == 'C') {
                    view_model_.select_next_device();
                    return true;
                }
                if (key == LV_KEY_ENTER || key == '\r' || key == '\n' || key == 's' ||
                    key == 'S') {
                    view_model_.begin_scan();
                    return true;
                }
                if (key == 'r' || key == 'R') {
                    view_model_.refresh_devices();
                    return true;
                }
            } else if (page == model::AppPage::Session) {
                if (view_model_.cable_session().handle_pin_key(key)) {
                    return true;
                }
                if (key == LV_KEY_ENTER || key == '\r' || key == '\n') {
                    view_model_.proxy_get_info_now();
                    return true;
                }
                if (key == 'r' || key == 'R') {
                    view_model_.start_hybrid_session();
                    return true;
                }
            } else if (page == model::AppPage::KeyDetail) {
                if (view_model_.handle_key_pin_key(key)) {
                    return true;
                }
                if (key == 's' || key == 'S') {
                    view_model_.begin_key_pin();
                    return true;
                }
                if (key == LV_KEY_UP || key == LV_KEY_LEFT || key == 'f' || key == 'F' ||
                    key == 'z' || key == 'Z') {
                    view_model_.scroll_detail(-1);
                    return true;
                }
                if (key == LV_KEY_DOWN || key == LV_KEY_RIGHT || key == 'x' || key == 'X' ||
                    key == 'c' || key == 'C') {
                    view_model_.scroll_detail(1);
                    return true;
                }
                if (key == 'r' || key == 'R' || key == LV_KEY_ENTER || key == '\r' ||
                    key == '\n') {
                    view_model_.probe_selected_device();
                    return true;
                }
            } else if (page == model::AppPage::Card) {
                if (key == LV_KEY_UP || key == LV_KEY_LEFT || key == 'f' || key == 'F' ||
                    key == 'z' || key == 'Z') {
                    view_model_.scroll_card(-1);
                    return true;
                }
                if (key == LV_KEY_DOWN || key == LV_KEY_RIGHT || key == 'x' || key == 'X' ||
                    key == 'c' || key == 'C') {
                    view_model_.scroll_card(1);
                    return true;
                }
                if (key == 'r' || key == 'R' || key == LV_KEY_ENTER || key == '\r' ||
                    key == '\n') {
                    view_model_.interrogate_card();
                    return true;
                }
            }
        }

        const bool is_escape = key == LV_KEY_ESC;
        const bool is_home_exit_key =
            key == '4' &&
            ((!long_pressed && page == model::AppPage::Keys) ||
             (long_pressed && exit_key_pressed_ == key));
        if (!is_escape && !is_home_exit_key) {
            return false;
        }

        if (long_pressed) {
            if (exit_key_pressed_ == key && exit_armed_) {
                stop_exit_hold();
                view_model_.request_quit();
            }
        } else {
            exit_key_pressed_ = key;
            exit_armed_ = page == model::AppPage::Keys;
            if (exit_armed_) {
                const char* held = key == '4' ? "4" : "ESC";
                toast_->show_persistent_highlighted("Hold ",
                                                    held,
                                                    " to exit",
                                                    view::widgets::ToastTone::Default);
                toast_->set_hold_progress(0, platform::kLongPressMs);
                track_exit_hold();
            }
        }
        return true;
    }

    void track_exit_hold() {
        if (!exit_progress_timer_) {
            exit_progress_timer_ = lv_timer_create(exit_progress_timer_cb, 30, this);
            if (!exit_progress_timer_) {
                return;
            }
        }
        lv_timer_resume(exit_progress_timer_);
        lv_timer_reset(exit_progress_timer_);
    }

    void stop_exit_hold() {
        if (exit_progress_timer_) {
            lv_timer_pause(exit_progress_timer_);
        }
        toast_->hide();
    }

    static void exit_progress_timer_cb(lv_timer_t* timer) {
        auto* self = static_cast<ShortcutController*>(lv_timer_get_user_data(timer));
        if (!self || !self->exit_armed_) {
            if (self && self->exit_progress_timer_) {
                lv_timer_pause(self->exit_progress_timer_);
            }
            return;
        }
        self->toast_->set_hold_progress(platform::held_key_elapsed_ms(), platform::kLongPressMs);
    }

    void handle_release(uint32_t key) {
        if (key == '7') {
            if (theme_armed_ && !theme_held_) {
                view_model_.cycle_accent();
            }
            theme_armed_ = false;
            theme_held_ = false;
            return;
        }

        if (key != exit_key_pressed_) {
            return;
        }

        if (exit_armed_) {
            stop_exit_hold();
        } else if (key == LV_KEY_ESC && view_model_.current_page() != model::AppPage::Keys) {
            if (view_model_.current_page() == model::AppPage::Session) {
                view_model_.stop_hybrid_session();
            }
            if (view_model_.current_page() == model::AppPage::Scan) {
                view_model_.cancel_scan();
            } else {
                view_model_.go_back();
            }
        }
        exit_key_pressed_ = 0;
        exit_armed_ = false;
    }

    static void prompt_cb(lv_observer_t* observer, lv_subject_t*) {
        auto* self = static_cast<ShortcutController*>(lv_observer_get_user_data(observer));
        if (!self || !self->toast_) {
            return;
        }
        const char* text = lv_subject_get_string(self->view_model_.prompt_subject());
        if (!text || text[0] == '\0') {
            return;
        }
        self->toast_->show(text, view::widgets::ToastTone::Warning, 2400);
    }

    static bool global_key_listener(uint32_t key,
                                    const char*,
                                    bool long_pressed,
                                    void* user_data) {
        auto* controller = static_cast<ShortcutController*>(user_data);
        return controller && controller->handle_key(key, long_pressed);
    }

    static void key_release_listener(uint32_t key, const char*, void* user_data) {
        auto* controller = static_cast<ShortcutController*>(user_data);
        if (controller) {
            controller->handle_release(key);
        }
    }

    viewmodel::BaseViewModel& view_model_;
    std::unique_ptr<view::widgets::Toast> toast_;
    std::unique_ptr<view::widgets::HelpPopup> help_popup_;
    lv_observer_t* prompt_observer_{nullptr};
    lv_timer_t* exit_progress_timer_{nullptr};
    uint32_t exit_key_pressed_{0};
    bool exit_armed_{false};
    bool theme_armed_{false};
    bool theme_held_{false};
};

#if !USE_DESKTOP
lv_display_t* init_device_display() {
#if APP_USE_DRM
    auto* display = lv_linux_drm_create();
    if (!display) {
        return nullptr;
    }

    if (lv_linux_drm_set_file(display, APP_DRM_DEVICE, APP_DRM_CONNECTOR_ID) != LV_RESULT_OK) {
        lv_display_delete(display);
        return nullptr;
    }

    platform::init_key_input(display);
    return display;
#else
    auto* display = lv_linux_fbdev_create();
    if (!display) {
        return nullptr;
    }

    if (lv_linux_fbdev_set_file(display, APP_FRAMEBUFFER_DEVICE) != LV_RESULT_OK) {
        lv_display_delete(display);
        return nullptr;
    }

    platform::init_key_input(display);
    return display;
#endif
}
#endif

} // namespace

int Application::run() {
    logger::Logger::init();
    logger::Logger::set_tag("fido-bt");

    lv_init();

    AssetManager assets;
    for (const auto& root : assets.roots()) {
        LOG_INFO("asset root: {}", root.string());
    }

    viewmodel::BaseViewModel view_model;
    const std::string user_config_path = writable_config_path();
    std::string loaded_config_path = APP_CONFIG_FILE;
    if (user_config_path != APP_CONFIG_FILE) {
        std::error_code filesystem_error;
        if (std::filesystem::is_regular_file(user_config_path, filesystem_error)) {
            loaded_config_path = user_config_path;
        }
    }

    ApplicationConfig config;
    std::string config_error;
    if (load_application_config(loaded_config_path, config, config_error)) {
        view_model.set_dark_mode(config.dark_mode);
        view_model.set_accent(config.accent);
        LOG_INFO("loaded config: {} (dark_mode={} accent={})",
                 loaded_config_path,
                 config.dark_mode ? "yes" : "no",
                 view_model.accent());
    } else {
        LOG_WARN("failed to load config {}: {}; using defaults", loaded_config_path, config_error);
    }

#if USE_DESKTOP
    DesktopSimulatorFrame simulator_frame(assets);
    auto* display = simulator_frame.display();
#else
    auto* display = init_device_display();
#endif
    if (!display) {
        LOG_ERROR("failed to initialize display");
        return 1;
    }

    auto* standard_font = assets.load_standard_font(14);
    const lv_font_t* theme_font = standard_font ? standard_font : LV_FONT_DEFAULT;
    view::apply_lvgl_theme(display, view_model.is_dark_mode(), theme_font, view_model.accent());

#if USE_DESKTOP
    simulator_frame.bind_dark_mode(view_model.dark_mode_subject());
#endif

    ScreenManager screen_manager(view_model, assets);
    screen_manager.start();
    ShortcutController shortcuts(view_model, assets);

    ThemePersistence theme_persistence{user_config_path,
                                       view_model.is_dark_mode(),
                                       view_model.accent(),
                                       &view_model,
                                       display,
                                       theme_font};
    auto* dark_mode_observer = lv_subject_add_observer(view_model.dark_mode_subject(),
                                                        persist_theme_observer,
                                                        &theme_persistence);
    auto* accent_observer = lv_subject_add_observer(view_model.accent_subject(),
                                                    persist_theme_observer,
                                                    &theme_persistence);

    bool running = true;
    auto* quit_observer = lv_subject_add_observer(view_model.quit_requested_subject(),
                                                  quit_requested_observer,
                                                  &running);

    LOG_INFO("LVGL app started at {}x{}", lv_display_get_horizontal_resolution(display),
             lv_display_get_vertical_resolution(display));
    platform::start_device_lock();
    while (running
#if USE_DESKTOP
           && simulator_frame.process_events()
#endif
    ) {
        lv_timer_handler();
        lv_delay_ms(platform::device_lock_screen_off() ? 50 : 5);
    }
    platform::stop_device_lock();

    if (quit_observer) {
        lv_observer_remove(quit_observer);
    }
    if (accent_observer) {
        lv_observer_remove(accent_observer);
    }
    if (dark_mode_observer) {
        lv_observer_remove(dark_mode_observer);
    }

    return 0;
}

} // namespace app
