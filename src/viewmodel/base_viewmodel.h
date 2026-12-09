/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include "base_model.h"
#include "cable_session.h"
#include "pcsc_status.h"
#include "subjects.h"

#include "lvgl.h"

#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace viewmodel {

class BaseViewModel {
public:
    BaseViewModel();
    ~BaseViewModel();

    BaseViewModel(const BaseViewModel&) = delete;
    BaseViewModel& operator=(const BaseViewModel&) = delete;

    lv_subject_t* title_subject();
    lv_subject_t* dark_mode_subject();
    lv_subject_t* current_page_subject();
    lv_subject_t* status_subject();
    lv_subject_t* device_list_subject();
    lv_subject_t* detail_subject();
    lv_subject_t* scan_status_subject();
    lv_subject_t* session_status_subject();
    lv_subject_t* pcsc_status_subject();
    lv_subject_t* card_detail_subject();
    lv_subject_t* card_scroll_subject();
    lv_subject_t* show_pcsc_subject();
    lv_subject_t* pcsc_available_subject();
    lv_subject_t* hidraw_present_subject();
    lv_subject_t* pcsc_reader_present_subject();
    lv_subject_t* quit_requested_subject();
    lv_subject_t* selected_index_subject();

    bool is_dark_mode() const;
    void set_dark_mode(bool enabled);
    void toggle_dark_mode();

    model::AppPage current_page() const;
    void show_keys_page();
    void show_key_detail_page();
    void show_scan_page();
    void show_session_page();
    void show_card_page();
    void go_back();

    void refresh_devices();
    void toggle_keys_source();
    void interrogate_card();
    void scroll_card(int direction);
    bool pcsc_available() const { return pcsc_available_; }
    bool hidraw_present() const { return hidraw_present_; }
    bool pcsc_reader_present() const { return pcsc_reader_present_; }
    bool showing_pcsc() const { return show_pcsc_; }
    void select_next_device();
    void select_prev_device();
    void open_selected_device();
    void probe_selected_device();

    void begin_scan();
    void on_qr_uri(const std::string& uri);
    void cancel_scan();

    void start_hybrid_session();
    void proxy_get_info_now();
    void stop_hybrid_session();

    void request_quit();

    const model::BaseModel& model() const { return model_; }
    fido::CableSession& cable_session() { return *cable_; }

private:
    void publish_all();
    void publish_devices();
    void publish_detail();
    void publish_pcsc_if_changed();
    void publish_hidraw_presence();
    void publish_reader_presence(bool present);
    void apply_card_detail(const platform::PcscInterrogation& result);
    void on_cable_status(fido::CableState state, const std::string& status);
    static void on_pcsc_interrogation(const platform::PcscInterrogation& result, void* user);
    static void deliver_pcsc_interrogation_async(void* user_data);
    static void deliver_cable_status_async(void* user_data);
    static void device_poll_timer_cb(lv_timer_t* timer);
    static std::string devices_fingerprint(const std::vector<fido::HidDeviceInfo>& devices);

    model::BaseModel model_;
    std::unique_ptr<fido::CableSession> cable_;
    std::mutex cable_status_mutex_;
    fido::CableState pending_cable_state_{fido::CableState::Idle};
    std::string pending_cable_status_;
    std::atomic<bool> cable_status_pending_{false};
    std::mutex pcsc_result_mutex_;
    platform::PcscInterrogation pending_pcsc_interrogation_{};
    bool pcsc_interrogation_pending_{false};
    lv_timer_t* device_poll_timer_{nullptr};
    std::string devices_fingerprint_;
    platform::PcscMonitor pcsc_monitor_;
    std::string pcsc_fingerprint_;
    bool pcsc_available_{false};
    bool hidraw_present_{false};
    bool pcsc_reader_present_{false};
    bool show_pcsc_{false};

    reactive::StringSubject<32> title_subject_;
    reactive::BoolSubject dark_mode_subject_;
    reactive::IntSubject current_page_subject_;
    reactive::StringSubject<96> status_subject_;
    reactive::StringSubject<512> device_list_subject_;
    reactive::StringSubject<256> detail_subject_;
    reactive::StringSubject<96> scan_status_subject_;
    reactive::StringSubject<128> session_status_subject_;
    reactive::StringSubject<768> pcsc_status_subject_;
    reactive::StringSubject<1024> card_detail_subject_;
    reactive::IntSubject card_scroll_subject_{0};
    reactive::BoolSubject show_pcsc_subject_{false};
    reactive::BoolSubject pcsc_available_subject_{false};
    reactive::BoolSubject hidraw_present_subject_{false};
    reactive::BoolSubject pcsc_reader_present_subject_{false};
    reactive::BoolSubject quit_requested_subject_;
    reactive::IntSubject selected_index_subject_;
};

} // namespace viewmodel
