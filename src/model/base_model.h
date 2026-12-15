/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include "types.h"

#include <string>
#include <vector>

namespace model {

enum class AppPage {
    Keys = 0,
    KeyDetail = 1,
    Scan = 2,
    Session = 3,
    Card = 4,
};

class BaseModel {
public:
    const char* app_title() const;

    bool dark_mode() const;
    void set_dark_mode(bool enabled);
    void toggle_dark_mode();

    int accent() const;
    void set_accent(int index);
    void cycle_accent();

    AppPage current_page() const;
    void set_current_page(AppPage page);

    const std::vector<fido::HidDeviceInfo>& devices() const;
    void set_devices(std::vector<fido::HidDeviceInfo> devices);
    int selected_device_index() const;
    void set_selected_device_index(int index);
    bool has_selected_device() const;
    const fido::HidDeviceInfo* selected_device() const;

    const fido::GetInfoResult& get_info() const;
    void set_get_info(fido::GetInfoResult info);
    const std::string& status_line() const;
    void set_status_line(std::string status);

    bool has_qr() const;
    const fido::QrPayload& qr_payload() const;
    void set_qr_payload(fido::QrPayload payload);
    void clear_qr_payload();

    fido::CableState cable_state() const;
    void set_cable_state(fido::CableState state);
    const std::string& cable_status() const;
    void set_cable_status(std::string status);

private:
    bool dark_mode_ = false;
    int accent_ = 0;
    AppPage current_page_ = AppPage::Keys;
    std::vector<fido::HidDeviceInfo> devices_;
    int selected_device_index_{-1};
    fido::GetInfoResult get_info_;
    std::string status_line_{"Scan USB keys"};
    bool has_qr_{false};
    fido::QrPayload qr_payload_{};
    fido::CableState cable_state_{fido::CableState::Idle};
    std::string cable_status_{"Idle"};
};

} // namespace model
