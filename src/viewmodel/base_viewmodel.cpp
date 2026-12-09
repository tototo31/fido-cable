/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#include "base_viewmodel.h"

#include "ctap2.h"
#include "ctap_hid.h"
#include "hidraw_enumerator.h"
#include "qr_parser.h"

#include <algorithm>
#include <cstdio>
#include <sstream>
#include <vector>

namespace viewmodel {
namespace {

int page_to_int(model::AppPage page) {
    return static_cast<int>(page);
}

const char* card_state_label(platform::PcscCardState state) {
    switch (state) {
    case platform::PcscCardState::Present:
        return "card in";
    case platform::PcscCardState::Mute:
        return "mute";
    case platform::PcscCardState::Offline:
        return "offline";
    case platform::PcscCardState::Empty:
        return "empty";
    }
    return "empty";
}

std::string one_line_name(std::string name) {
    for (char& ch : name) {
        if (ch == '\n' || ch == '\r') {
            ch = ' ';
        }
    }
    constexpr size_t kMax = 36;
    if (name.size() > kMax) {
        name.resize(kMax);
        if (kMax >= 3) {
            name.replace(kMax - 3, 3, "...");
        }
    }
    return name;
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
        return "PC/SC no readers";
    }

    std::ostringstream oss;
    const size_t shown = std::min<size_t>(snap.readers.size(), 2);
    for (size_t i = 0; i < shown; ++i) {
        if (i != 0) {
            oss << '\n';
        }
        oss << card_state_label(snap.readers[i].state) << "  " << one_line_name(snap.readers[i].name);
    }
    if (snap.readers.size() > shown) {
        oss << "\n+" << (snap.readers.size() - shown);
    }
    return oss.str();
}

std::string pcsc_fingerprint(const platform::PcscSnapshot& snap) {
    std::ostringstream oss;
    oss << static_cast<int>(snap.availability) << '|' << snap.detail << '|';
    for (const auto& reader : snap.readers) {
        oss << reader.name << '=' << static_cast<int>(reader.state) << ';';
    }
    return oss.str();
}

} // namespace

BaseViewModel::BaseViewModel()
    : cable_(std::make_unique<fido::CableSession>()),
      title_subject_(model_.app_title()),
      dark_mode_subject_(model_.dark_mode()),
      current_page_subject_(page_to_int(model_.current_page())),
      status_subject_(model_.status_line().c_str()),
      device_list_subject_(""),
      detail_subject_(""),
      scan_status_subject_("Point at browser QR"),
      session_status_subject_("Idle"),
      pcsc_status_subject_(""),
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
    lv_async_call_cancel(deliver_cable_status_async, this);
    cable_status_pending_ = false;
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

lv_subject_t* BaseViewModel::current_page_subject() {
    return current_page_subject_.native();
}

lv_subject_t* BaseViewModel::status_subject() {
    return status_subject_.native();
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

lv_subject_t* BaseViewModel::pcsc_status_subject() {
    return pcsc_status_subject_.native();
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

model::AppPage BaseViewModel::current_page() const {
    return model_.current_page();
}

void BaseViewModel::show_keys_page() {
    model_.set_current_page(model::AppPage::Keys);
    publish_all();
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

void BaseViewModel::go_back() {
    switch (model_.current_page()) {
    case model::AppPage::KeyDetail:
    case model::AppPage::Scan:
    case model::AppPage::Session:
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
    auto devices = fido::enumerate_fido_hidraw_devices(include_mock);
    devices_fingerprint_ = devices_fingerprint(devices);
    model_.set_devices(std::move(devices));
    if (model_.devices().empty()) {
        model_.set_status_line("No FIDO hidraw keys");
    } else {
        model_.set_status_line(std::to_string(model_.devices().size()) + " key(s)");
    }
    publish_devices();
    publish_all();
}

void BaseViewModel::select_next_device() {
    if (model_.devices().empty()) {
        return;
    }
    const int next = (model_.selected_device_index() + 1) % static_cast<int>(model_.devices().size());
    model_.set_selected_device_index(next);
    publish_devices();
    publish_all();
}

void BaseViewModel::select_prev_device() {
    if (model_.devices().empty()) {
        return;
    }
    int prev = model_.selected_device_index() - 1;
    if (prev < 0) {
        prev = static_cast<int>(model_.devices().size()) - 1;
    }
    model_.set_selected_device_index(prev);
    publish_devices();
    publish_all();
}

void BaseViewModel::open_selected_device() {
    if (!model_.has_selected_device()) {
        model_.set_status_line("Select a key first");
        publish_all();
        return;
    }
    probe_selected_device();
    show_key_detail_page();
}

void BaseViewModel::probe_selected_device() {
    const auto* device_info = model_.selected_device();
    if (!device_info) {
        model_.set_status_line("No key selected");
        publish_detail();
        publish_all();
        return;
    }

    model_.set_status_line("Probing...");
    status_subject_.set(model_.status_line().c_str());
    // Flush LVGL so "Probing..." is visible before the blocking hidraw I/O.
    lv_timer_handler();

    fido::CtapHidDevice device;
    std::string error;
    if (!device.open(*device_info, error)) {
        model_.set_status_line(error);
        model_.set_get_info({});
        publish_detail();
        publish_all();
        return;
    }

    fido::GetInfoResult info;
    if (!fido::authenticator_get_info(device, info, error)) {
        model_.set_status_line(error);
        model_.set_get_info({});
        publish_detail();
        publish_all();
        return;
    }

    model_.set_get_info(std::move(info));
    model_.set_status_line("getInfo OK");
    publish_detail();
    publish_all();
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
    if (!model_.has_selected_device()) {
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
    const platform::PcscSnapshot snap = pcsc_monitor_.snapshot();
    const std::string fingerprint = pcsc_fingerprint(snap);
    if (fingerprint == pcsc_fingerprint_) {
        return;
    }
    pcsc_fingerprint_ = fingerprint;
    pcsc_status_subject_.set(format_pcsc_status(snap).c_str());
}

void BaseViewModel::publish_devices() {
    std::ostringstream oss;
    const auto& devices = model_.devices();
    if (devices.empty()) {
        oss << "(none)";
    } else {
        for (size_t i = 0; i < devices.size(); ++i) {
            if (i) {
                oss << "\n";
            }
            const auto& device = devices[i];
            const bool selected = static_cast<int>(i) == model_.selected_device_index();
            oss << (selected ? ">" : " ");
            if (!device.manufacturer.empty() &&
                device.product.find(device.manufacturer) == std::string::npos) {
                oss << device.manufacturer << " ";
            }
            oss << device.product;
            char ids[32];
            std::snprintf(ids,
                          sizeof(ids),
                          "%04x:%04x",
                          device.vendor_id,
                          device.product_id);
            oss << " " << ids;
            if (device.mock) {
                oss << " [mock]";
            }
        }
    }
    device_list_subject_.set(oss.str().c_str());
    selected_index_subject_.set(model_.selected_device_index());
}

void BaseViewModel::publish_detail() {
    std::ostringstream oss;
    if (const auto* device = model_.selected_device()) {
        oss << device->product << "\n";
        if (!device->manufacturer.empty()) {
            oss << device->manufacturer << "\n";
        }
        char ids[32];
        std::snprintf(ids, sizeof(ids), "%04x:%04x", device->vendor_id, device->product_id);
        oss << ids << "\n" << device->path << "\n";
        if (!device->serial.empty()) {
            oss << device->serial << "\n";
        }
    }
    const auto& info = model_.get_info();
    if (!info.summary.empty()) {
        oss << info.summary;
        if (!info.option_flags.empty()) {
            oss << "\n";
            for (size_t i = 0; i < info.option_flags.size() && i < 4; ++i) {
                if (i) {
                    oss << " ";
                }
                oss << info.option_flags[i];
            }
        }
    } else {
        oss << model_.status_line();
    }
    detail_subject_.set(oss.str().c_str());
}

void BaseViewModel::publish_all() {
    title_subject_.set(model_.app_title());
    dark_mode_subject_.set(model_.dark_mode());
    current_page_subject_.set(page_to_int(model_.current_page()));
    status_subject_.set(model_.status_line().c_str());
    session_status_subject_.set(model_.cable_status().c_str());
    publish_devices();
    publish_detail();
}

} // namespace viewmodel
