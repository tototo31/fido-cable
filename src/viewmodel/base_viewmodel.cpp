/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#include "base_viewmodel.h"

#include "ctap2.h"
#include "theme.h"
#include "ctap_hid.h"
#include "ctap_pcsc.h"
#include "ctap_st25r.h"
#include "hidraw_enumerator.h"
#include "key_manage.h"
#include "qr_parser.h"
#include "st25r_cap.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <chrono>
#include <sstream>
#include <strings.h>
#include <thread>
#include <vector>

namespace viewmodel {
namespace {

void secure_clear_pin(std::string& value);

int page_to_int(model::AppPage page) {
    return static_cast<int>(page);
}

std::string one_line_name(std::string name, size_t max = 36) {
    for (char& ch : name) {
        if (ch == '\n' || ch == '\r') {
            ch = ' ';
        }
    }
    if (name.size() > max) {
        name.resize(max);
        if (max >= 3) {
            name.replace(max - 3, 3, "...");
        }
    }
    return name;
}

std::string short_reader_name(std::string name) {
    name = one_line_name(std::move(name), 80);
    const auto bracket = name.find(" [");
    if (bracket != std::string::npos) {
        name.resize(bracket);
    }
    const auto paren = name.find(" (");
    if (paren != std::string::npos) {
        name.resize(paren);
    }
    const char* suffixes[] = {" Contact Reader", " Contactless Reader", " Smart Card Reader"};
    for (const char* suffix : suffixes) {
        const size_t len = std::strlen(suffix);
        if (name.size() > len && name.compare(name.size() - len, len, suffix) == 0) {
            name.resize(name.size() - len);
            break;
        }
    }
    return one_line_name(std::move(name), 24);
}

std::string card_name_from_atr(const std::vector<uint8_t>& atr) {
    std::string best;
    std::string current;
    auto consider = [&]() {
        if (current.size() >= 4 && current.size() > best.size()) {
            best = current;
        }
        current.clear();
    };
    for (uint8_t byte : atr) {
        if (byte >= 0x21 && byte <= 0x7E) {
            current.push_back(static_cast<char>(byte));
        } else {
            consider();
        }
    }
    consider();
    return best.empty() ? "card" : best;
}

const platform::PcscReader* presented_reader(const std::vector<platform::PcscReader>& readers) {
    const platform::PcscReader* mute = nullptr;
    for (const auto& reader : readers) {
        if (reader.name.empty()) {
            continue;
        }
        if (reader.state == platform::PcscCardState::Present) {
            return &reader;
        }
        if (reader.state == platform::PcscCardState::Mute && !mute) {
            mute = &reader;
        }
    }
    return mute;
}

std::string reader_card_label(const platform::PcscReader& reader) {
    if (reader.state == platform::PcscCardState::Mute) {
        return short_reader_name(reader.name) + "  mute";
    }
    return short_reader_name(reader.name) + "  " + card_name_from_atr(reader.atr);
}

bool contains_ci(const std::string& text, const char* needle) {
    const auto found = std::search(text.begin(), text.end(), needle, needle + std::strlen(needle),
                                   [](char left, char right) {
                                       return std::tolower(static_cast<unsigned char>(left)) ==
                                              std::tolower(static_cast<unsigned char>(right));
                                   });
    return found != text.end();
}

bool is_card_authenticator_path(const std::string& path) {
    return fido::is_pcsc_path(path) || fido::is_st25r_path(path);
}

// Yubico USB keys expose a FIDO hidraw interface and a CCID interface.
// Listing both would show the same physical key twice.
bool is_yubikey_hid(const fido::HidDeviceInfo& device) {
    if (device.mock || is_card_authenticator_path(device.path)) {
        return false;
    }
    if (device.vendor_id == 0x1050) {
        return true;
    }
    return contains_ci(device.manufacturer, "yubico") || contains_ci(device.product, "yubikey") ||
           contains_ci(device.product, "yubico");
}

bool is_yubikey_ccid_reader(const std::string& name) {
    return contains_ci(name, "yubikey") || contains_ci(name, "yubico");
}

bool yubikey_hid_present(const std::vector<fido::HidDeviceInfo>& devices) {
    for (const auto& device : devices) {
        if (is_yubikey_hid(device)) {
            return true;
        }
    }
    return false;
}

std::string atr_fingerprint(const std::vector<uint8_t>& atr) {
    std::string out;
    out.reserve(atr.size() * 2);
    for (uint8_t byte : atr) {
        char buf[3];
        std::snprintf(buf, sizeof(buf), "%02x", byte);
        out += buf;
    }
    return out;
}

fido::HidDeviceInfo fido_card_device(const platform::PcscReader& reader) {
    fido::HidDeviceInfo info;
    info.path = fido::pcsc_path_for_reader(reader.name);
    info.manufacturer = "PC/SC";
    info.product = reader_card_label(reader);
    return info;
}

fido::HidDeviceInfo st25r_card_device() {
    fido::HidDeviceInfo info;
    info.path = platform::kSt25rPath;
    info.manufacturer = "ST25R";
    info.product = "Cap NFC  FIDO card";
    return info;
}

std::string flatten_name(std::string name) {
    for (char& ch : name) {
        if (ch == '\n' || ch == '\r') {
            ch = ' ';
        }
    }
    return name;
}

std::string format_atr_body(const std::vector<uint8_t>& atr) {
    if (atr.empty()) {
        return "No ATR";
    }
    std::ostringstream oss;
    oss << atr.size() << (atr.size() == 1 ? " byte" : " bytes");
    char byte[4];
    for (size_t i = 0; i < atr.size(); ++i) {
        oss << (i % 8 == 0 ? '\n' : ' ');
        std::snprintf(byte, sizeof(byte), "%02X", atr[i]);
        oss << byte;
    }
    return oss.str();
}

const char* protocol_phrase(int protocol) {
    switch (protocol) {
    case 1:
        return "Protocol T=0";
    case 2:
        return "Protocol T=1";
    case 3:
        return "Protocol T=0 and T=1";
    case 4:
        return "Raw protocol";
    default:
        return "Protocol unknown";
    }
}

std::string format_card_detail(const platform::PcscInterrogation& result) {
    switch (result.status) {
    case platform::PcscInterrogation::Status::NoCard:
        if (result.detail == "card mute") {
            return "Card mute";
        }
        if (result.detail == "no readers") {
            return "No readers";
        }
        return "No card";
    case platform::PcscInterrogation::Status::Busy:
        return "Card busy";
    case platform::PcscInterrogation::Status::Unsupported:
        return "PC/SC unavailable";
    case platform::PcscInterrogation::Status::Error:
        return result.detail.empty() ? "Read failed" : "Read failed\n" + flatten_name(result.detail);
    case platform::PcscInterrogation::Status::Ok:
        break;
    }
    std::ostringstream oss;
    oss << "Card read\n\n";
    oss << flatten_name(result.reader.empty() ? "Card" : result.reader) << '\n' << protocol_phrase(result.protocol);
    oss << "\n\nATR\n" << format_atr_body(result.atr);
    std::string text = oss.str();
    constexpr size_t kMax = 1000;
    if (text.size() > kMax) {
        text.resize(kMax);
    }
    return text;
}

std::string format_pcsc_status(const platform::PcscSnapshot& snap) {
    switch (snap.availability) {
    case platform::PcscAvailability::Unsupported:
        return "PC/SC unavailable";
    case platform::PcscAvailability::DaemonDown:
        return "PC/SC daemon down";
    case platform::PcscAvailability::Error:
        return "PC/SC error";
    case platform::PcscAvailability::Ready:
        break;
    }
    if (snap.readers.empty()) {
        return "No readers";
    }

    std::ostringstream oss;
    oss << snap.readers.size() << (snap.readers.size() == 1 ? " reader" : " readers");
    for (const auto& reader : snap.readers) {
        const char* state = "empty";
        std::string extra;
        switch (reader.state) {
        case platform::PcscCardState::Present:
            state = "present";
            extra = card_name_from_atr(reader.atr);
            break;
        case platform::PcscCardState::Mute:
            state = "mute";
            break;
        case platform::PcscCardState::Offline:
            state = "offline";
            break;
        case platform::PcscCardState::Empty:
            state = "empty";
            break;
        }
        std::string name = short_reader_name(reader.name);
        if (name.empty()) {
            name = "Reader";
        }
        oss << '\n' << state << '\t' << name;
        if (!extra.empty() && extra != "card") {
            oss << "  " << extra;
        } else if (reader.state == platform::PcscCardState::Present) {
            oss << "  card in";
        } else {
            oss << "  " << state;
        }
    }
    return oss.str();
}

std::string pcsc_fingerprint(const platform::PcscSnapshot& snap) {
    std::ostringstream oss;
    oss << static_cast<int>(snap.availability) << '|' << snap.detail << '|';
    for (const auto& reader : snap.readers) {
        oss << reader.name << '=' << static_cast<int>(reader.state) << ':';
        for (uint8_t byte : reader.atr) {
            char hex[3];
            std::snprintf(hex, sizeof(hex), "%02x", byte);
            oss << hex;
        }
        oss << ';';
    }
    return oss.str();
}

} // namespace

BaseViewModel::BaseViewModel()
    : cable_(std::make_unique<fido::CableSession>()),
      title_subject_(model_.app_title()),
      dark_mode_subject_(model_.dark_mode()),
      accent_subject_(model_.accent()),
      current_page_subject_(page_to_int(model_.current_page())),
      status_subject_(model_.status_line().c_str()),
      device_list_subject_(""),
      detail_subject_(""),
      scan_status_subject_("Point at browser QR"),
      session_status_subject_("Idle"),
      session_state_subject_(static_cast<int>(fido::CableState::Idle)),
      session_phase_subject_(0),
      session_pin_length_subject_(-1),
      pcsc_status_subject_(""),
      card_detail_subject_(""),
      quit_requested_subject_(false),
      selected_index_subject_(0) {
#if USE_DESKTOP
    cable_->set_allow_mock(true);
#else
    // Device builds drive a real caBLE helper (BLE advert + Google tunnel + USB).
    cable_->set_allow_mock(false);
#endif
    cable_->set_status_callback([this](fido::CableState state, const std::string& status) {
        // Cable worker threads must not touch LVGL subjects directly.
        {
            std::lock_guard lock(cable_status_mutex_);
            // Prefer sticky failure over a racing later "complete/idle" line.
            if (cable_status_pending_ && pending_cable_state_ == fido::CableState::Failed &&
                state != fido::CableState::Failed) {
                return;
            }
            pending_cable_state_ = state;
            pending_cable_status_ = status;
            cable_status_pending_ = true;
        }
        lv_async_call(deliver_cable_status_async, this);
    });
    pcsc_monitor_.set_interrogate_handler(&BaseViewModel::on_pcsc_interrogation, this);
    pcsc_monitor_.set_snapshot_handler(&BaseViewModel::on_pcsc_snapshot, this);
    pcsc_monitor_.start();
    start_st25r_poll();
    refresh_devices();
    publish_pcsc_if_changed();
    device_poll_timer_ = lv_timer_create(device_poll_timer_cb, 1000, this);
}

BaseViewModel::~BaseViewModel() {
    // Drop the LVGL timer before PcscMonitor's destructor joins its worker.
    if (device_poll_timer_) {
        lv_timer_delete(device_poll_timer_);
        device_poll_timer_ = nullptr;
    }
    // Join the PC/SC worker before dropping a queued interrogation update.
    pcsc_monitor_.shutdown();
    stop_st25r_poll();
    lv_async_call_cancel(deliver_cable_status_async, this);
    lv_async_call_cancel(deliver_pcsc_interrogation_async, this);
    lv_async_call_cancel(deliver_pcsc_snapshot_async, this);
    lv_async_call_cancel(deliver_st25r_snapshot_async, this);
    cable_status_pending_ = false;
    pcsc_interrogation_pending_ = false;
    pcsc_snapshot_queued_.store(false);
    st25r_snapshot_queued_.store(false);
    cable_->stop();
}

std::string BaseViewModel::devices_fingerprint(const std::vector<fido::HidDeviceInfo>& devices) {
    std::ostringstream oss;
    for (const auto& device : devices) {
        oss << device.path << '|' << device.vendor_id << ':' << device.product_id << '|'
            << device.product << ';';
    }
    return oss.str();
}

void BaseViewModel::device_poll_timer_cb(lv_timer_t* timer) {
    auto* self = static_cast<BaseViewModel*>(lv_timer_get_user_data(timer));
    if (!self) {
        return;
    }
    self->publish_pcsc_if_changed();
    // Skip while a live hybrid session owns the USB key / busy camera scan.
    if (self->model_.current_page() == model::AppPage::Session ||
        self->model_.current_page() == model::AppPage::Scan) {
        return;
    }
#if USE_DESKTOP
    const bool include_mock = true;
#else
    const bool include_mock = false;
#endif
    auto devices = fido::enumerate_fido_hidraw_devices(include_mock);
    const std::string fingerprint = devices_fingerprint(devices);
    if (fingerprint == self->devices_fingerprint_) {
        return;
    }
    self->refresh_devices();
}

void BaseViewModel::deliver_cable_status_async(void* user_data) {
    auto* self = static_cast<BaseViewModel*>(user_data);
    if (!self) {
        return;
    }
    fido::CableState state = fido::CableState::Idle;
    std::string status;
    {
        std::lock_guard lock(self->cable_status_mutex_);
        if (!self->cable_status_pending_) {
            return;
        }
        self->cable_status_pending_ = false;
        state = self->pending_cable_state_;
        status = self->pending_cable_status_;
    }
    self->on_cable_status(state, status);
}

lv_subject_t* BaseViewModel::title_subject() {
    return title_subject_.native();
}

lv_subject_t* BaseViewModel::dark_mode_subject() {
    return dark_mode_subject_.native();
}

lv_subject_t* BaseViewModel::accent_subject() {
    return accent_subject_.native();
}

lv_subject_t* BaseViewModel::current_page_subject() {
    return current_page_subject_.native();
}

lv_subject_t* BaseViewModel::status_subject() {
    return status_subject_.native();
}

lv_subject_t* BaseViewModel::prompt_subject() {
    return prompt_subject_.native();
}

lv_subject_t* BaseViewModel::prompt_tick_subject() {
    return prompt_tick_.native();
}

void BaseViewModel::prompt_user(const char* message) {
    prompt_subject_.set(message ? message : "");
    prompt_tick_.set(prompt_tick_.value() + 1);
}

lv_subject_t* BaseViewModel::device_list_subject() {
    return device_list_subject_.native();
}

lv_subject_t* BaseViewModel::detail_subject() {
    return detail_subject_.native();
}

lv_subject_t* BaseViewModel::scan_status_subject() {
    return scan_status_subject_.native();
}

lv_subject_t* BaseViewModel::session_status_subject() {
    return session_status_subject_.native();
}

lv_subject_t* BaseViewModel::session_state_subject() {
    return session_state_subject_.native();
}

lv_subject_t* BaseViewModel::session_phase_subject() {
    return session_phase_subject_.native();
}

lv_subject_t* BaseViewModel::session_pin_length_subject() {
    return session_pin_length_subject_.native();
}

lv_subject_t* BaseViewModel::pcsc_status_subject() {
    return pcsc_status_subject_.native();
}

lv_subject_t* BaseViewModel::card_detail_subject() {
    return card_detail_subject_.native();
}

lv_subject_t* BaseViewModel::card_scroll_subject() {
    return card_scroll_subject_.native();
}

lv_subject_t* BaseViewModel::detail_scroll_subject() {
    return detail_scroll_subject_.native();
}

lv_subject_t* BaseViewModel::show_pcsc_subject() {
    return show_pcsc_subject_.native();
}

lv_subject_t* BaseViewModel::pcsc_available_subject() {
    return pcsc_available_subject_.native();
}

lv_subject_t* BaseViewModel::hidraw_present_subject() {
    return hidraw_present_subject_.native();
}

lv_subject_t* BaseViewModel::pcsc_reader_present_subject() {
    return pcsc_reader_present_subject_.native();
}

lv_subject_t* BaseViewModel::st25r_ready_subject() {
    return st25r_ready_subject_.native();
}

lv_subject_t* BaseViewModel::card_row_subject() {
    return card_row_subject_.native();
}

lv_subject_t* BaseViewModel::quit_requested_subject() {
    return quit_requested_subject_.native();
}

lv_subject_t* BaseViewModel::selected_index_subject() {
    return selected_index_subject_.native();
}

bool BaseViewModel::is_dark_mode() const {
    return model_.dark_mode();
}

void BaseViewModel::set_dark_mode(bool enabled) {
    model_.set_dark_mode(enabled);
    publish_all();
}

void BaseViewModel::toggle_dark_mode() {
    model_.toggle_dark_mode();
    publish_all();
}

int BaseViewModel::accent() const {
    const int index = model_.accent();
    if (index < 0) {
        return 0;
    }
    return index % view::kAccentCount;
}

void BaseViewModel::set_accent(int index) {
    if (index < 0) {
        index = 0;
    }
    model_.set_accent(index % view::kAccentCount);
    accent_subject_.set(model_.accent());
}

void BaseViewModel::cycle_accent() {
    set_accent(model_.accent() + 1);
}

model::AppPage BaseViewModel::current_page() const {
    return model_.current_page();
}

void BaseViewModel::show_keys_page() {
    model_.set_current_page(model::AppPage::Keys);
    refresh_devices();
}

void BaseViewModel::show_key_detail_page() {
    model_.set_current_page(model::AppPage::KeyDetail);
    publish_all();
}

void BaseViewModel::show_scan_page() {
    model_.set_current_page(model::AppPage::Scan);
    scan_status_subject_.set("Point at browser QR");
    publish_all();
}

void BaseViewModel::show_session_page() {
    model_.set_current_page(model::AppPage::Session);
    publish_all();
}

void BaseViewModel::show_card_page() {
    model_.set_current_page(model::AppPage::Card);
    publish_all();
}

void BaseViewModel::go_back() {
    switch (model_.current_page()) {
    case model::AppPage::KeyDetail:
        cancel_key_pin();
        show_keys_page();
        break;
    case model::AppPage::Scan:
    case model::AppPage::Session:
    case model::AppPage::Card:
        show_keys_page();
        break;
    case model::AppPage::Keys:
        break;
    }
}

void BaseViewModel::refresh_devices() {
#if USE_DESKTOP
    const bool include_mock = true;
#else
    const bool include_mock = false;
#endif
    raw_devices_ = fido::enumerate_fido_hidraw_devices(include_mock);
    devices_fingerprint_ = devices_fingerprint(raw_devices_);
    apply_visible_devices();
    rebuild_listed_cards();
    const bool selecting_card = list_row_selects_card();
    if (!selecting_card && model_.selected_device_index() >= 0) {
        list_row_ = model_.selected_device_index();
    }
    publish_keys_list_status();
    publish_devices();
    publish_all();
}

void BaseViewModel::select_next_device() {
    rebuild_listed_cards();
    const int count = list_row_count();
    if (count <= 0) {
        return;
    }
    list_row_ = (list_row_ + 1) % count;
    publish_devices();
    publish_all();
}

void BaseViewModel::select_prev_device() {
    rebuild_listed_cards();
    const int count = list_row_count();
    if (count <= 0) {
        return;
    }
    list_row_ -= 1;
    if (list_row_ < 0) {
        list_row_ = count - 1;
    }
    publish_devices();
    publish_all();
}

void BaseViewModel::open_selected_device() {
    rebuild_listed_cards();
    clamp_list_row();
    if (list_row_selects_card()) {
        const platform::PcscReader* card = selected_listed_card();
        if (card && card->state == platform::PcscCardState::Present && card_is_fido(*card)) {
            sync_selected_authenticator();
            probe_selected_device();
            show_key_detail_page();
            return;
        }
        interrogate_card();
        return;
    }
    if (!model_.has_selected_device()) {
        prompt_user("Insert a USB key");
        return;
    }
    probe_selected_device();
    show_key_detail_page();
}

void BaseViewModel::probe_selected_device() {
    cancel_key_pin();
    const auto* device_info = model_.selected_device();
    if (!device_info) {
        pin_supported_ = false;
        pin_set_ = false;
        pin_retries_ = -1;
        model_.set_get_info({});
        model_.set_status_line("Insert a USB key");
        publish_detail();
        publish_all();
        return;
    }

    model_.set_status_line("Probing...");
    status_subject_.set(model_.status_line().c_str());
    // Flush LVGL so "Probing..." is visible before the blocking hidraw I/O.
    lv_timer_handler();

    std::string error;
    fido::GetInfoResult info;
    if (fido::is_pcsc_path(device_info->path)) {
        fido::CtapPcscDevice device;
        if (!device.open(fido::pcsc_reader_from_path(device_info->path), error) ||
            !fido::authenticator_get_info(device, info, error)) {
            pin_supported_ = false;
            pin_set_ = false;
            pin_retries_ = -1;
            model_.set_status_line(error);
            model_.set_get_info({});
            publish_detail();
            publish_all();
            return;
        }
    } else if (fido::is_st25r_path(device_info->path)) {
        fido::CtapSt25rDevice device;
        platform::St25rCap::instance().set_exclusive(true);
        bool probed = device.open(error) && fido::authenticator_get_info(device, info, error);
        if (!probed) {
            device.close();
            std::this_thread::sleep_for(std::chrono::milliseconds(250));
            probed = device.open(error) && fido::authenticator_get_info(device, info, error);
        }
        if (!device.is_open()) {
            platform::St25rCap::instance().set_exclusive(false);
        }
        if (!probed) {
            pin_supported_ = false;
            pin_set_ = false;
            pin_retries_ = -1;
            model_.set_status_line(error);
            model_.set_get_info({});
            publish_detail();
            publish_all();
            return;
        }
    } else {
        fido::CtapHidDevice device;
        if (!device.open(*device_info, error) || !fido::authenticator_get_info(device, info, error)) {
            pin_supported_ = false;
            pin_set_ = false;
            pin_retries_ = -1;
            model_.set_status_line(error);
            model_.set_get_info({});
            publish_detail();
            publish_all();
            return;
        }
    }

    note_client_pin(info);
    model_.set_get_info(std::move(info));
    if (pin_set_) {
        refresh_pin_retries(*device_info);
    } else {
        pin_retries_ = -1;
    }
    model_.set_status_line("getInfo OK");
    publish_detail();
    publish_all();
}

void BaseViewModel::note_client_pin(const fido::GetInfoResult& info) {
    pin_supported_ = false;
    pin_set_ = false;
    for (const auto& flag : info.option_flags) {
        if (flag.rfind("clientPin=", 0) != 0) {
            continue;
        }
        pin_supported_ = true;
        pin_set_ = flag.size() > 10 && flag.back() == '1';
        return;
    }
}

void BaseViewModel::refresh_pin_retries(const fido::HidDeviceInfo& device) {
    pin_retries_ = -1;
    int retries = -1;
    std::string error;
    if (fido::key_pin_retries(device.path, retries, error) && retries >= 0) {
        pin_retries_ = retries;
    }
}

lv_subject_t* BaseViewModel::key_pin_length_subject() {
    return key_pin_length_subject_.native();
}

bool BaseViewModel::key_pin_active() const {
    return key_pin_step_ != KeyPinStep::Idle;
}

void BaseViewModel::cancel_key_pin() {
    secure_clear_pin(key_pin_buf_);
    secure_clear_pin(key_pin_current_);
    secure_clear_pin(key_pin_fresh_);
    key_pin_step_ = KeyPinStep::Idle;
    key_pin_length_subject_.set(-1);
}

void BaseViewModel::begin_key_pin() {
    if (key_pin_active()) {
        return;
    }
    const auto* device = model_.selected_device();
    if (!device || (device->path.rfind("/dev/hidraw", 0) != 0 && !is_card_authenticator_path(device->path))) {
        model_.set_status_line("USB key required");
        publish_all();
        return;
    }
    if (model_.get_info().summary.empty()) {
        model_.set_status_line("Probe the key first");
        publish_all();
        return;
    }
    if (!pin_supported_) {
        model_.set_status_line("This key has no PIN");
        publish_all();
        return;
    }
    secure_clear_pin(key_pin_buf_);
    secure_clear_pin(key_pin_current_);
    secure_clear_pin(key_pin_fresh_);
    key_pin_step_ = pin_set_ ? KeyPinStep::Current : KeyPinStep::Fresh;
    model_.set_status_line(pin_set_ ? "Current PIN" : "New PIN");
    key_pin_length_subject_.set(0);
    publish_all();
}

void BaseViewModel::submit_key_pin() {
    if (key_pin_buf_.size() < 4 || key_pin_buf_.size() > 63) {
        model_.set_status_line("Use 4 to 63 characters");
        publish_all();
        return;
    }
    if (key_pin_step_ == KeyPinStep::Current) {
        key_pin_current_.swap(key_pin_buf_);
        secure_clear_pin(key_pin_buf_);
        key_pin_step_ = KeyPinStep::Fresh;
        model_.set_status_line("New PIN");
        key_pin_length_subject_.set(0);
        publish_all();
        return;
    }
    if (key_pin_step_ == KeyPinStep::Fresh) {
        key_pin_fresh_.swap(key_pin_buf_);
        secure_clear_pin(key_pin_buf_);
        key_pin_step_ = KeyPinStep::Confirm;
        model_.set_status_line("Repeat new PIN");
        key_pin_length_subject_.set(0);
        publish_all();
        return;
    }
    if (key_pin_step_ != KeyPinStep::Confirm) {
        return;
    }
    if (key_pin_buf_ != key_pin_fresh_) {
        secure_clear_pin(key_pin_buf_);
        secure_clear_pin(key_pin_fresh_);
        key_pin_step_ = KeyPinStep::Fresh;
        model_.set_status_line("PINs do not match");
        key_pin_length_subject_.set(0);
        publish_all();
        return;
    }

    const auto* device = model_.selected_device();
    if (!device) {
        cancel_key_pin();
        model_.set_status_line("No key selected");
        publish_all();
        return;
    }
    const bool changing = pin_set_;
    model_.set_status_line("Touch the key");
    status_subject_.set(model_.status_line().c_str());
    lv_timer_handler();

    std::string error;
    const bool ok = changing ? fido::key_change_pin(device->path, key_pin_current_, key_pin_fresh_, error)
                             : fido::key_set_pin(device->path, key_pin_fresh_, error);
    const std::string saved_error = error;
    cancel_key_pin();
    if (!ok) {
        if (changing) {
            refresh_pin_retries(*device);
            publish_detail();
        }
        model_.set_status_line(saved_error.empty() ? "PIN change failed" : saved_error);
        publish_all();
        return;
    }
    probe_selected_device();
    model_.set_status_line(changing ? "PIN changed" : "PIN set");
    publish_all();
}

bool BaseViewModel::handle_key_pin_key(uint32_t key) {
    if (!key_pin_active()) {
        return false;
    }
    if (key == LV_KEY_ENTER || key == '\r' || key == '\n') {
        if (key_pin_buf_.empty()) {
            return true;
        }
        submit_key_pin();
        return true;
    }
    if (key == LV_KEY_ESC) {
        if (!key_pin_buf_.empty()) {
            secure_clear_pin(key_pin_buf_);
            key_pin_length_subject_.set(0);
            return true;
        }
        cancel_key_pin();
        model_.set_status_line("getInfo OK");
        publish_all();
        return true;
    }
    if (key == LV_KEY_BACKSPACE || key == LV_KEY_DEL) {
        if (!key_pin_buf_.empty()) {
            explicit_bzero(&key_pin_buf_.back(), 1);
            key_pin_buf_.pop_back();
        }
        key_pin_length_subject_.set(static_cast<int>(key_pin_buf_.size()));
        return true;
    }
    if (key >= 0x20 && key <= 0x7e && key_pin_buf_.size() < 63) {
        key_pin_buf_.push_back(static_cast<char>(key));
        key_pin_length_subject_.set(static_cast<int>(key_pin_buf_.size()));
        return true;
    }
    return key_pin_active();
}

void BaseViewModel::publish_home_title() {
    const char* title = model_.app_title();
    if (show_pcsc_ && model_.current_page() == model::AppPage::Keys) {
        title = "PC/SC";
    }
    title_subject_.set(title);
}

void BaseViewModel::toggle_keys_source() {
    if (!pcsc_supported_) {
        return;
    }
    show_pcsc_ = !show_pcsc_;
    show_pcsc_subject_.set(show_pcsc_);
    publish_home_title();
}

void BaseViewModel::interrogate_card() {
    rebuild_listed_cards();
    const bool on_card = model_.current_page() == model::AppPage::Card;
    const bool from_list = model_.current_page() == model::AppPage::Keys && !show_pcsc_ && list_row_selects_card();
    if (!show_pcsc_ && !on_card && !from_list) {
        return;
    }
    if (!on_card) {
        const char* prompt = nullptr;
        if (!pcsc_supported_) {
            prompt = "PC/SC unavailable";
        } else if (!pcsc_available_ || bridge_readers_.empty()) {
            prompt = "Insert a reader";
        } else if (from_list) {
            const platform::PcscReader* card = selected_listed_card();
            const bool ready = card && (card->state == platform::PcscCardState::Present ||
                                        card->state == platform::PcscCardState::Mute);
            if (!ready) {
                prompt = "Insert a card";
            }
        } else {
            bool ready = false;
            for (const auto& reader : bridge_readers_) {
                if (reader.state == platform::PcscCardState::Present ||
                    reader.state == platform::PcscCardState::Mute) {
                    ready = true;
                    break;
                }
            }
            if (!ready) {
                prompt = "Insert a card";
            }
        }
        if (prompt) {
            prompt_user(prompt);
            return;
        }
    }
    if (!pcsc_supported_) {
        card_detail_subject_.set("PC/SC unavailable");
        return;
    }
    if (!pcsc_available_) {
        std::string line = pcsc_status_subject_.value() ? pcsc_status_subject_.value() : "";
        const auto nl = line.find('\n');
        if (nl != std::string::npos) {
            line.resize(nl);
        }
        card_detail_subject_.set(line.empty() ? "Insert a reader" : line.c_str());
        return;
    }
    std::string reader;
    if (from_list) {
        if (const platform::PcscReader* card = selected_listed_card()) {
            reader = card->name;
        }
    }
    card_detail_subject_.set("Reading card...");
    if (!on_card) {
        show_card_page();
    }
    pcsc_monitor_.request_interrogate(reader);
}

void BaseViewModel::scroll_card(int direction) {
    if (model_.current_page() != model::AppPage::Card || direction == 0) {
        return;
    }
    card_scroll_subject_.set(card_scroll_subject_.value() + (direction > 0 ? 1 : -1));
}

void BaseViewModel::scroll_detail(int direction) {
    if (model_.current_page() != model::AppPage::KeyDetail || direction == 0) {
        return;
    }
    detail_scroll_subject_.set(detail_scroll_subject_.value() + (direction > 0 ? 1 : -1));
}

void BaseViewModel::on_pcsc_interrogation(const platform::PcscInterrogation& result, void* user) {
    auto* self = static_cast<BaseViewModel*>(user);
    if (!self) {
        return;
    }
    {
        std::lock_guard lock(self->pcsc_result_mutex_);
        self->pending_pcsc_interrogation_ = result;
        self->pcsc_interrogation_pending_ = true;
    }
    lv_async_call(deliver_pcsc_interrogation_async, self);
}

void BaseViewModel::deliver_pcsc_interrogation_async(void* user_data) {
    auto* self = static_cast<BaseViewModel*>(user_data);
    if (!self) {
        return;
    }
    self->publish_pcsc_if_changed();
}

void BaseViewModel::on_pcsc_snapshot(void* user) {
    auto* self = static_cast<BaseViewModel*>(user);
    if (!self) {
        return;
    }
    // Coalesce a burst of polls into one LVGL turn. publish reads the latest snapshot.
    bool expected = false;
    if (!self->pcsc_snapshot_queued_.compare_exchange_strong(expected, true)) {
        return;
    }
    lv_async_call(deliver_pcsc_snapshot_async, self);
}

void BaseViewModel::deliver_pcsc_snapshot_async(void* user_data) {
    auto* self = static_cast<BaseViewModel*>(user_data);
    if (!self) {
        return;
    }
    self->pcsc_snapshot_queued_.store(false);
    self->publish_pcsc_if_changed();
}

void BaseViewModel::apply_card_detail(const platform::PcscInterrogation& result) {
    card_detail_subject_.set(format_card_detail(result).c_str());
}

void BaseViewModel::begin_scan() {
    model_.clear_qr_payload();
    scan_status_subject_.set("Scanning...");
    show_scan_page();
}

void BaseViewModel::on_qr_uri(const std::string& uri) {
    std::string error;
    fido::QrPayload payload;
    const std::string actual = (uri == "MOCK_READY") ? fido::sample_fido_qr_uri() : uri;
    if (!fido::parse_fido_qr_uri(actual, payload, error)) {
        scan_status_subject_.set(error.c_str());
        return;
    }
    model_.set_qr_payload(std::move(payload));
    scan_status_subject_.set(fido::flow_hint_label(model_.qr_payload().flow));
    start_hybrid_session();
}

void BaseViewModel::cancel_scan() {
    show_keys_page();
}

void BaseViewModel::start_hybrid_session() {
    if (!model_.has_qr()) {
        model_.set_cable_status("Scan a QR first");
        publish_all();
        return;
    }
    rebuild_listed_cards();
    sync_selected_authenticator();
    if (list_row_selects_card() || !model_.has_selected_device()) {
        model_.set_cable_status("Select a USB key first");
        show_keys_page();
        publish_all();
        return;
    }

    cable_->stop();
    std::string error;
    if (!cable_->start(model_.qr_payload(), *model_.selected_device(), error)) {
        model_.set_cable_state(fido::CableState::Failed);
        model_.set_cable_status(error);
        publish_all();
        return;
    }
    show_session_page();
}

void BaseViewModel::proxy_get_info_now() {
    std::string error;
    if (!cable_->mock_inject_get_info(error)) {
        model_.set_cable_status(error);
        session_status_subject_.set(error.c_str());
        publish_all();
    }
}

void BaseViewModel::stop_hybrid_session() {
    cable_->stop();
    model_.set_cable_state(fido::CableState::Idle);
    model_.set_cable_status("Stopped");
    publish_all();
}

void BaseViewModel::request_quit() {
    cable_->stop();
    quit_requested_subject_.set(true);
}

void BaseViewModel::on_cable_status(fido::CableState state, const std::string& status) {
    model_.set_cable_state(state);
    model_.set_cable_status(status);
    session_status_subject_.set(status.c_str());
    publish_all();
}

void BaseViewModel::publish_pcsc_if_changed() {
    platform::PcscInterrogation result;
    bool have_result = false;
    {
        std::lock_guard lock(pcsc_result_mutex_);
        if (pcsc_interrogation_pending_) {
            pcsc_interrogation_pending_ = false;
            result = pending_pcsc_interrogation_;
            have_result = true;
        }
    }
    if (have_result) {
        apply_card_detail(result);
    }
    const platform::PcscSnapshot snap = pcsc_monitor_.snapshot();
    if (snap.generation == last_pcsc_generation_) {
        return;
    }
    last_pcsc_generation_ = snap.generation;

    // A reader-list glitch must not blank key 5 or leave the PC/SC pane.
    if (snap.availability == platform::PcscAvailability::Error && pcsc_available_) {
        daemon_down_streak_ = 0;
        return;
    }
    if (snap.availability == platform::PcscAvailability::DaemonDown && pcsc_available_) {
        ++daemon_down_streak_;
        if (daemon_down_streak_ < 2) {
            return;
        }
    } else {
        daemon_down_streak_ = 0;
    }

    const std::string fingerprint = pcsc_fingerprint(snap);
    if (fingerprint == pcsc_fingerprint_) {
        return;
    }
    pcsc_fingerprint_ = fingerprint;
    pcsc_status_subject_.set(format_pcsc_status(snap).c_str());
    const bool available = snap.availability == platform::PcscAvailability::Ready;
    const bool supported = snap.availability != platform::PcscAvailability::Unsupported;
    if (supported != pcsc_supported_) {
        pcsc_supported_ = supported;
        pcsc_available_subject_.set(supported);
    }
    if (available != pcsc_available_) {
        pcsc_available_ = available;
    }
    publish_reader_presence(available && !snap.readers.empty());
    if (available) {
        bridge_readers_ = snap.readers;
    } else {
        bridge_readers_.clear();
    }
    apply_visible_devices();
    // A present FIDO card is listed as a key. Other present cards stay card rows.
    publish_devices();
    if (model_.current_page() == model::AppPage::Keys) {
        publish_keys_list_status();
        status_subject_.set(model_.status_line().c_str());
    }
    if (model_.current_page() == model::AppPage::KeyDetail) {
        publish_detail();
    }
}

void BaseViewModel::apply_visible_devices() {
    model_.set_devices(raw_devices_);
}

bool BaseViewModel::card_is_fido(const platform::PcscReader& reader) {
    if (reader.state != platform::PcscCardState::Present) {
        return false;
    }
    const std::string key = reader.name + ":" + atr_fingerprint(reader.atr);
    const auto cached = fido_card_cache_.find(key);
    if (cached != fido_card_cache_.end()) {
        return cached->second;
    }
    // A live hybrid session already holds the reader. Reuse the last SELECT
    // result instead of connecting again while the helper owns the card.
    if (cable_ && cable_->running()) {
        return false;
    }
    std::string error;
    const bool is_fido = fido::pcsc_card_is_fido(reader.name, error);
    fido_card_cache_[key] = is_fido;
    return is_fido;
}

void BaseViewModel::rebuild_listed_cards() {
    listed_cards_.clear();
    std::vector<fido::HidDeviceInfo> devices = raw_devices_;
    const bool hide_yubikey_ccid = yubikey_hid_present(raw_devices_);
    for (const auto& reader : bridge_readers_) {
        if (reader.state != platform::PcscCardState::Present && reader.state != platform::PcscCardState::Mute) {
            continue;
        }
        if (hide_yubikey_ccid && is_yubikey_ccid_reader(reader.name)) {
            continue;
        }
        if (card_is_fido(reader)) {
            devices.push_back(fido_card_device(reader));
            continue;
        }
        listed_cards_.push_back(reader);
    }
    if (st25r_fido_) {
        devices.push_back(st25r_card_device());
    }
    model_.set_devices(std::move(devices));
}

void BaseViewModel::sync_selected_authenticator() {
    rebuild_listed_cards();
    clamp_list_row();
    if (list_row_ >= 0 && list_row_ < static_cast<int>(model_.devices().size())) {
        model_.set_selected_device_index(list_row_);
    }
}

void BaseViewModel::publish_keys_list_status() {
    rebuild_listed_cards();
    const int count = list_row_count();
    if (count <= 0) {
        model_.set_status_line("No FIDO hidraw keys");
    } else {
        model_.set_status_line(std::to_string(count) + " key(s)");
    }
}

int BaseViewModel::list_row_count() const {
    return static_cast<int>(model_.devices().size() + listed_cards_.size());
}

void BaseViewModel::clamp_list_row() {
    const int count = list_row_count();
    if (count <= 0) {
        list_row_ = 0;
        return;
    }
    if (list_row_ < 0 || list_row_ >= count) {
        list_row_ = 0;
    }
}

bool BaseViewModel::list_row_selects_card() const {
    const int device_count = static_cast<int>(model_.devices().size());
    return list_row_ >= device_count && list_row_ < device_count + static_cast<int>(listed_cards_.size());
}

const platform::PcscReader* BaseViewModel::selected_listed_card() const {
    if (!list_row_selects_card()) {
        return nullptr;
    }
    const int device_count = static_cast<int>(model_.devices().size());
    return &listed_cards_[static_cast<size_t>(list_row_ - device_count)];
}

void BaseViewModel::publish_devices() {
    std::ostringstream oss;
    rebuild_listed_cards();
    clamp_list_row();
    const auto& devices = model_.devices();
    bool any = false;
    for (size_t i = 0; i < devices.size(); ++i) {
        if (any) {
            oss << "\n";
        }
        any = true;
        const auto& device = devices[i];
        const bool selected = static_cast<int>(i) == list_row_;
        oss << (selected ? ">" : " ");
        if (is_card_authenticator_path(device.path)) {
            oss << device.product;
            continue;
        }
        if (!device.manufacturer.empty() &&
            device.product.find(device.manufacturer) == std::string::npos) {
            oss << device.manufacturer << " ";
        }
        oss << device.product;
        char ids[32];
        std::snprintf(ids, sizeof(ids), "%04x:%04x", device.vendor_id, device.product_id);
        oss << " " << ids;
        if (device.mock) {
            oss << " [mock]";
        }
    }
    for (size_t i = 0; i < listed_cards_.size(); ++i) {
        if (any) {
            oss << "\n";
        }
        any = true;
        const bool selected = static_cast<int>(devices.size() + i) == list_row_;
        oss << (selected ? ">" : " ") << reader_card_label(listed_cards_[i]);
    }
    if (!any) {
        oss << "(none)";
    }
    device_list_subject_.set(oss.str().c_str());
    selected_index_subject_.set(list_row_);
    if (list_row_ >= 0 && list_row_ < static_cast<int>(devices.size())) {
        model_.set_selected_device_index(list_row_);
    }
    const bool card_selected = list_row_selects_card();
    if (card_selected != card_row_selected_) {
        card_row_selected_ = card_selected;
        card_row_subject_.set(card_selected);
    }
    publish_hidraw_presence();
}

void BaseViewModel::publish_hidraw_presence() {
    bool present = false;
    for (const auto& device : model_.devices()) {
        if (!device.mock) {
            present = true;
            break;
        }
    }
    if (present == hidraw_present_) {
        return;
    }
    hidraw_present_ = present;
    hidraw_present_subject_.set(present);
}

void BaseViewModel::publish_reader_presence(bool present) {
    if (present == pcsc_reader_present_) {
        return;
    }
    pcsc_reader_present_ = present;
    pcsc_reader_present_subject_.set(present);
}

void BaseViewModel::publish_st25r_ready(bool ready) {
    if (ready == st25r_ready_) {
        return;
    }
    st25r_ready_ = ready;
    st25r_ready_subject_.set(ready);
}

namespace {

const char* option_phrase(const std::string& key) {
    if (key == "rk") {
        return "Resident keys";
    }
    if (key == "up") {
        return "User presence";
    }
    if (key == "uv") {
        return "User verify";
    }
    if (key == "plat") {
        return "Platform authenticator";
    }
    if (key == "clientPin") {
        return "Client PIN";
    }
    if (key == "pinUvAuthToken") {
        return "PIN or UV token";
    }
    if (key == "makeCredUvNotRqd") {
        return "Register without UV";
    }
    if (key == "alwaysUv") {
        return "Always verify";
    }
    if (key == "credMgmt" || key == "credentialMgmtPreview") {
        return "Manage credentials";
    }
    if (key == "bioEnroll" || key == "uvBioEnroll" || key == "userVerificationMgmtPreview") {
        return "Fingerprint enroll";
    }
    if (key == "authnrCfg" || key == "uvAcfg" || key == "authenticatorConfig") {
        return "Authenticator config";
    }
    if (key == "largeBlobs") {
        return "Large blobs";
    }
    if (key == "ep") {
        return "Enterprise attestation";
    }
    if (key == "setMinPINLength") {
        return "Minimum PIN length";
    }
    if (key == "noMcGaPermissionsWithClientPin") {
        return "No extra permissions with PIN";
    }
    return nullptr;
}

std::string version_phrase(const std::string& raw) {
    if (raw == "FIDO_2_0") {
        return "FIDO 2.0";
    }
    if (raw == "FIDO_2_1") {
        return "FIDO 2.1";
    }
    if (raw == "FIDO_2_1_PRE") {
        return "FIDO 2.1 preview";
    }
    if (raw == "U2F_V2") {
        return "U2F";
    }
    return raw;
}

std::string extension_phrase(const std::string& raw) {
    if (raw == "hmac-secret") {
        return "HMAC secret";
    }
    if (raw == "hmac-secret-mc") {
        return "HMAC secret on register";
    }
    if (raw == "credProtect") {
        return "Credential protection";
    }
    if (raw == "credBlob") {
        return "Credential blob";
    }
    if (raw == "largeBlobKey") {
        return "Large blob key";
    }
    if (raw == "minPinLength") {
        return "Minimum PIN length";
    }
    if (raw == "uvm") {
        return "User verification methods";
    }
    return raw;
}

struct OptionLine {
    std::string text;
    bool on{false};
};

struct PinNote {
    bool known{false};
    bool supported{false};
    bool set{false};
    int retries{-1};
};

void secure_clear_pin(std::string& value) {
    if (!value.empty()) {
        explicit_bzero(value.data(), value.size());
        value.clear();
        value.shrink_to_fit();
    }
}

void append_block(std::ostringstream& oss, const std::string& block) {
    if (block.empty()) {
        return;
    }
    if (oss.tellp() > 0) {
        oss << "\n\n";
    }
    oss << block;
}

std::string lines_from(const std::vector<std::string>& items) {
    std::ostringstream body;
    for (size_t i = 0; i < items.size(); ++i) {
        if (i) {
            body << '\n';
        }
        body << items[i];
    }
    return body.str();
}

std::string format_key_detail(const fido::HidDeviceInfo* device,
                              const fido::GetInfoResult& info,
                              const std::vector<platform::PcscReader>& readers,
                              const PinNote& pin) {
    const bool probed = !info.summary.empty();
    std::ostringstream oss;
    if (!device) {
        append_block(oss, "Insert a USB key");
    } else {
        std::ostringstream id;
        if (fido::is_pcsc_path(device->path)) {
            id << flatten_name(device->product.empty() ? "FIDO card" : device->product);
            id << '\n' << flatten_name(fido::pcsc_reader_from_path(device->path));
        } else if (fido::is_st25r_path(device->path)) {
            id << flatten_name(device->product.empty() ? "Cap NFC FIDO card" : device->product);
            id << '\n' << "ST25R cap";
        } else {
            id << flatten_name(device->product.empty() ? "USB key" : device->product);
            std::string meta = flatten_name(device->manufacturer);
            char ids[32];
            std::snprintf(ids, sizeof(ids), "%04x:%04x", device->vendor_id, device->product_id);
            if (!meta.empty()) {
                meta += "  ";
            }
            meta += ids;
            id << '\n' << meta;
            if (!probed) {
                if (!device->path.empty()) {
                    id << '\n' << flatten_name(device->path);
                }
                if (!device->serial.empty()) {
                    id << '\n' << flatten_name(device->serial);
                }
            }
        }
        append_block(oss, id.str());
    }

    if (pin.known) {
        std::ostringstream body;
        if (!pin.supported) {
            body << "Not supported on this key";
        } else if (!pin.set) {
            body << "Not set\nS sets a PIN";
        } else {
            body << "Set";
            if (pin.retries >= 0) {
                body << "\n" << pin.retries << (pin.retries == 1 ? " try left" : " tries left");
            }
            body << "\nS changes the PIN";
        }
        append_block(oss, std::string("PIN\n") + body.str());
    }

    if (probed) {
        if (!info.versions.empty()) {
            std::vector<std::string> versions;
            versions.reserve(info.versions.size());
            for (const auto& version : info.versions) {
                versions.push_back(version_phrase(version));
            }
            append_block(oss, std::string("Versions\n") + lines_from(versions));
        }
        if (info.has_aaguid) {
            append_block(oss, std::string("AAGUID\n") + fido::format_aaguid(info.aaguid));
        }
        if (!info.option_flags.empty()) {
            std::vector<OptionLine> options;
            options.reserve(info.option_flags.size());
            for (const auto& flag : info.option_flags) {
                const auto eq = flag.rfind('=');
                const std::string key = eq == std::string::npos ? flag : flag.substr(0, eq);
                if (key.empty()) {
                    continue;
                }
                const bool on = eq != std::string::npos && eq + 1 < flag.size() && flag[eq + 1] == '1';
                const char* phrase = option_phrase(key);
                OptionLine line;
                line.on = on;
                line.text = std::string(phrase ? phrase : key.c_str()) + (on ? ": on" : ": off");
                options.push_back(std::move(line));
            }
            std::stable_sort(options.begin(), options.end(), [](const OptionLine& a, const OptionLine& b) {
                return a.on && !b.on;
            });
            std::ostringstream body;
            for (size_t i = 0; i < options.size(); ++i) {
                if (i) {
                    body << '\n';
                }
                body << options[i].text;
            }
            append_block(oss, std::string("Options\n") + body.str());
        }
        if (!info.extensions.empty()) {
            std::vector<std::string> extensions;
            extensions.reserve(info.extensions.size());
            for (const auto& extension : info.extensions) {
                extensions.push_back(extension_phrase(extension));
            }
            append_block(oss, std::string("Extensions\n") + lines_from(extensions));
        }
        if (device && fido::is_pcsc_path(device->path)) {
            append_block(oss, std::string("PC/SC\n") + flatten_name(fido::pcsc_reader_from_path(device->path)));
        } else if (device && fido::is_st25r_path(device->path)) {
            append_block(oss, "Cap NFC\nKeep the card on the cap");
        } else if (device) {
            std::ostringstream usb;
            usb << flatten_name(device->path);
            if (!device->serial.empty()) {
                usb << '\n' << flatten_name(device->serial);
            }
            append_block(oss, std::string("USB\n") + usb.str());
        }
    }

    std::string text = oss.str();
    constexpr size_t kMax = 1000;
    if (text.size() > kMax) {
        text.resize(kMax);
    }
    return text;
}

} // namespace

void BaseViewModel::publish_detail() {
    const fido::HidDeviceInfo* device = model_.selected_device();
    PinNote pin;
    pin.known = !model_.get_info().summary.empty();
    pin.supported = pin_supported_;
    pin.set = pin_set_;
    pin.retries = pin_retries_;
    detail_subject_.set(format_key_detail(device, model_.get_info(), bridge_readers_, pin).c_str());
}

void BaseViewModel::start_st25r_poll() {
    if (!platform::St25rCap::instance().supported()) {
        return;
    }
    st25r_stop_.store(false);
    st25r_thread_ = std::thread([this]() {
        while (!st25r_stop_.load()) {
            platform::St25rCapSnapshot snapshot;
            std::string error;
            platform::St25rCap::instance().poll_fido(snapshot, error);
            {
                std::lock_guard lock(st25r_result_mutex_);
                pending_st25r_snapshot_ = snapshot;
                st25r_snapshot_pending_ = true;
            }
            if (!st25r_snapshot_queued_.exchange(true)) {
                lv_async_call(deliver_st25r_snapshot_async, this);
            }
            for (int i = 0; i < 10 && !st25r_stop_.load(); ++i) {
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }
        }
    });
}

void BaseViewModel::stop_st25r_poll() {
    st25r_stop_.store(true);
    if (st25r_thread_.joinable()) {
        st25r_thread_.join();
    }
}

void BaseViewModel::deliver_st25r_snapshot_async(void* user_data) {
    auto* self = static_cast<BaseViewModel*>(user_data);
    if (!self) {
        return;
    }
    self->st25r_snapshot_queued_.store(false);
    self->publish_st25r_if_changed();
}

void BaseViewModel::publish_st25r_if_changed() {
    platform::St25rCapSnapshot snapshot;
    {
        std::lock_guard lock(st25r_result_mutex_);
        if (!st25r_snapshot_pending_) {
            return;
        }
        st25r_snapshot_pending_ = false;
        snapshot = pending_st25r_snapshot_;
    }
    if (snapshot.generation == last_st25r_generation_) {
        return;
    }
    last_st25r_generation_ = snapshot.generation;
    // A live hybrid session already holds the cap. Keep the last FIDO result
    // and reader-ready state instead of selecting the applet again.
    if (cable_ && cable_->running()) {
        return;
    }
    publish_st25r_ready(snapshot.reader_ready);
    const bool fido = snapshot.fido;
    if (fido == st25r_fido_) {
        return;
    }
    st25r_fido_ = fido;
    publish_devices();
    if (model_.current_page() == model::AppPage::Keys) {
        publish_keys_list_status();
        status_subject_.set(model_.status_line().c_str());
    }
}

void BaseViewModel::publish_session_visuals() {
    const auto state = model_.cable_state();
    switch (state) {
    case fido::CableState::WaitingForPhone:
        session_phase_ = 0;
        break;
    case fido::CableState::Advertising:
        session_phase_ = 1;
        break;
    case fido::CableState::TunnelConnected:
        session_phase_ = 2;
        break;
    case fido::CableState::Proxying:
        session_phase_ = 3;
        break;
    case fido::CableState::Completed:
        session_phase_ = 4;
        break;
    case fido::CableState::Idle:
        session_phase_ = 0;
        break;
    case fido::CableState::Failed:
        break;
    }
    session_state_subject_.set(static_cast<int>(state));
    session_phase_subject_.set(session_phase_);
    session_pin_length_subject_.set(cable_ ? cable_->pin_length() : -1);
}

void BaseViewModel::publish_all() {
    publish_home_title();
    dark_mode_subject_.set(model_.dark_mode());
    accent_subject_.set(model_.accent());
    current_page_subject_.set(page_to_int(model_.current_page()));
    status_subject_.set(model_.status_line().c_str());
    session_status_subject_.set(model_.cable_status().c_str());
    publish_session_visuals();
    publish_devices();
    publish_detail();
}

} // namespace viewmodel
