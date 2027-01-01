/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include "base_model.h"
#include "cable_session.h"
#include "pcsc_status.h"
#include "st25r_cap.h"
#include "subjects.h"

#include "lvgl.h"

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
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
    lv_subject_t* accent_subject();
    lv_subject_t* current_page_subject();
    lv_subject_t* status_subject();
    lv_subject_t* prompt_subject();
    lv_subject_t* prompt_tick_subject();
    lv_subject_t* device_list_subject();
    lv_subject_t* detail_subject();
    lv_subject_t* scan_status_subject();
    lv_subject_t* session_status_subject();
    lv_subject_t* session_state_subject();
    lv_subject_t* session_phase_subject();
    lv_subject_t* session_pin_length_subject();
    lv_subject_t* pcsc_status_subject();
    lv_subject_t* card_detail_subject();
    lv_subject_t* card_scroll_subject();
    lv_subject_t* detail_scroll_subject();
    lv_subject_t* show_pcsc_subject();
    lv_subject_t* pcsc_available_subject();
    lv_subject_t* hidraw_present_subject();
    lv_subject_t* pcsc_reader_present_subject();
    lv_subject_t* st25r_ready_subject();
    lv_subject_t* quit_requested_subject();
    lv_subject_t* selected_index_subject();

    bool is_dark_mode() const;
    void set_dark_mode(bool enabled);
    void toggle_dark_mode();
    int accent() const;
    void set_accent(int index);
    void cycle_accent();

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
    void scroll_detail(int direction);
    bool pcsc_available() const { return pcsc_available_; }
    // True once PC/SC is part of this build, including when the daemon is down or no reader is attached.
    bool pcsc_supported() const { return pcsc_supported_; }
    bool hidraw_present() const { return hidraw_present_; }
    bool pcsc_reader_present() const { return pcsc_reader_present_; }
    bool st25r_ready() const { return st25r_ready_; }
    bool showing_pcsc() const { return show_pcsc_; }
    bool card_row_selected() const { return card_row_selected_; }
    lv_subject_t* card_row_subject();
    void select_next_device();
    void select_prev_device();
    void open_selected_device();
    void probe_selected_device();
    void begin_key_pin();
    // Returns true when the key was used for PIN entry or to cancel it.
    bool handle_key_pin_key(uint32_t key);
    bool key_pin_active() const;
    lv_subject_t* key_pin_length_subject();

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
    void prompt_user(const char* message);
    void publish_all();
    void publish_home_title();
    void publish_session_visuals();
    void publish_devices();
    void publish_detail();
    void cancel_key_pin();
    void submit_key_pin();
    void note_client_pin(const fido::GetInfoResult& info);
    void refresh_pin_retries(const fido::HidDeviceInfo& device);
    void publish_pcsc_if_changed();
    void start_st25r_poll();
    void stop_st25r_poll();
    void publish_st25r_if_changed();
    void publish_hidraw_presence();
    void publish_reader_presence(bool present);
    void publish_st25r_ready(bool ready);
    void apply_visible_devices();
    void rebuild_listed_cards();
    void sync_selected_authenticator();
    bool card_is_fido(const platform::PcscReader& reader);
    void publish_keys_list_status();
    int list_row_count() const;
    void clamp_list_row();
    bool list_row_selects_card() const;
    const platform::PcscReader* selected_listed_card() const;
    void apply_card_detail(const platform::PcscInterrogation& result);
    void on_cable_status(fido::CableState state, const std::string& status);
    static void on_pcsc_interrogation(const platform::PcscInterrogation& result, void* user);
    static void deliver_pcsc_interrogation_async(void* user_data);
    static void on_pcsc_snapshot(void* user);
    static void deliver_pcsc_snapshot_async(void* user_data);
    static void deliver_st25r_snapshot_async(void* user_data);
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
    std::atomic<bool> pcsc_snapshot_queued_{false};
    lv_timer_t* device_poll_timer_{nullptr};
    std::string devices_fingerprint_;
    std::vector<fido::HidDeviceInfo> raw_devices_;
    platform::PcscMonitor pcsc_monitor_;
    std::string pcsc_fingerprint_;
    uint64_t last_pcsc_generation_{~uint64_t{0}};
    int daemon_down_streak_{0};
    bool pcsc_available_{false};
    bool pcsc_supported_{false};
    bool hidraw_present_{false};
    bool pcsc_reader_present_{false};
    bool st25r_ready_{false};
    bool show_pcsc_{false};
    // Last Ready reader list, kept across a single Error so the reader line does not flicker.
    std::vector<platform::PcscReader> bridge_readers_;
    // Card rows drawn on the hidraw list, in the same order as the cursor.
    std::vector<platform::PcscReader> listed_cards_;
    std::unordered_map<std::string, bool> fido_card_cache_;
    std::thread st25r_thread_;
    std::mutex st25r_result_mutex_;
    platform::St25rCapSnapshot pending_st25r_snapshot_{};
    bool st25r_snapshot_pending_{false};
    std::atomic<bool> st25r_snapshot_queued_{false};
    std::atomic<bool> st25r_stop_{false};
    uint64_t last_st25r_generation_{~uint64_t{0}};
    bool st25r_fido_{false};
    int list_row_{0};
    bool card_row_selected_{false};
    int session_phase_{0};
    enum class KeyPinStep { Idle, Current, Fresh, Confirm };
    KeyPinStep key_pin_step_{KeyPinStep::Idle};
    std::string key_pin_buf_;
    std::string key_pin_current_;
    std::string key_pin_fresh_;
    bool pin_supported_{false};
    bool pin_set_{false};
    int pin_retries_{-1};

    reactive::StringSubject<32> title_subject_;
    reactive::BoolSubject dark_mode_subject_;
    reactive::IntSubject accent_subject_;
    reactive::IntSubject current_page_subject_;
    reactive::StringSubject<96> status_subject_;
    reactive::StringSubject<48> prompt_subject_{""};
    reactive::IntSubject prompt_tick_{0};
    reactive::StringSubject<512> device_list_subject_;
    reactive::StringSubject<1024> detail_subject_;
    reactive::StringSubject<96> scan_status_subject_;
    reactive::StringSubject<128> session_status_subject_;
    reactive::IntSubject session_state_subject_;
    reactive::IntSubject session_phase_subject_;
    reactive::IntSubject session_pin_length_subject_;
    reactive::IntSubject key_pin_length_subject_{-1};
    reactive::StringSubject<768> pcsc_status_subject_;
    reactive::StringSubject<1024> card_detail_subject_;
    reactive::IntSubject card_scroll_subject_{0};
    reactive::IntSubject detail_scroll_subject_{0};
    reactive::BoolSubject show_pcsc_subject_{false};
    reactive::BoolSubject pcsc_available_subject_{false};
    reactive::BoolSubject hidraw_present_subject_{false};
    reactive::BoolSubject pcsc_reader_present_subject_{false};
    reactive::BoolSubject st25r_ready_subject_{false};
    reactive::BoolSubject card_row_subject_{false};
    reactive::BoolSubject quit_requested_subject_;
    reactive::IntSubject selected_index_subject_;
};

} // namespace viewmodel
