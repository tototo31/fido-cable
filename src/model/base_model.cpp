/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#include "base_model.h"

namespace model {

const char* BaseModel::app_title() const {
    switch (current_page_) {
    case AppPage::Keys:
        return "FIDO Keys";
    case AppPage::KeyDetail:
        return "Key Info";
    case AppPage::Scan:
        return "Scan QR";
    case AppPage::Session:
        return "Hybrid";
    case AppPage::Card:
        return "Card";
    }
    return "Fido CaBLE";
}

bool BaseModel::dark_mode() const {
    return dark_mode_;
}

void BaseModel::set_dark_mode(bool enabled) {
    dark_mode_ = enabled;
}

void BaseModel::toggle_dark_mode() {
    dark_mode_ = !dark_mode_;
}

int BaseModel::accent() const {
    return accent_;
}

void BaseModel::set_accent(int index) {
    accent_ = index < 0 ? 0 : index;
}

void BaseModel::cycle_accent() {
    accent_ += 1;
}

AppPage BaseModel::current_page() const {
    return current_page_;
}

void BaseModel::set_current_page(AppPage page) {
    current_page_ = page;
}

const std::vector<fido::HidDeviceInfo>& BaseModel::devices() const {
    return devices_;
}

void BaseModel::set_devices(std::vector<fido::HidDeviceInfo> devices) {
    std::string selected_path;
    if (selected_device_index_ >= 0 &&
        selected_device_index_ < static_cast<int>(devices_.size())) {
        selected_path = devices_[static_cast<size_t>(selected_device_index_)].path;
    }

    devices_ = std::move(devices);
    if (devices_.empty()) {
        selected_device_index_ = -1;
        return;
    }

    if (!selected_path.empty()) {
        for (size_t i = 0; i < devices_.size(); ++i) {
            if (devices_[i].path == selected_path) {
                selected_device_index_ = static_cast<int>(i);
                return;
            }
        }
    }

    if (selected_device_index_ < 0 ||
        selected_device_index_ >= static_cast<int>(devices_.size())) {
        selected_device_index_ = 0;
    }
}

int BaseModel::selected_device_index() const {
    return selected_device_index_;
}

void BaseModel::set_selected_device_index(int index) {
    if (index < 0 || index >= static_cast<int>(devices_.size())) {
        selected_device_index_ = devices_.empty() ? -1 : 0;
        return;
    }
    selected_device_index_ = index;
}

bool BaseModel::has_selected_device() const {
    return selected_device() != nullptr;
}

const fido::HidDeviceInfo* BaseModel::selected_device() const {
    if (selected_device_index_ < 0 ||
        selected_device_index_ >= static_cast<int>(devices_.size())) {
        return nullptr;
    }
    return &devices_[static_cast<size_t>(selected_device_index_)];
}

const fido::GetInfoResult& BaseModel::get_info() const {
    return get_info_;
}

void BaseModel::set_get_info(fido::GetInfoResult info) {
    get_info_ = std::move(info);
}

const std::string& BaseModel::status_line() const {
    return status_line_;
}

void BaseModel::set_status_line(std::string status) {
    status_line_ = std::move(status);
}

bool BaseModel::has_qr() const {
    return has_qr_;
}

const fido::QrPayload& BaseModel::qr_payload() const {
    return qr_payload_;
}

void BaseModel::set_qr_payload(fido::QrPayload payload) {
    qr_payload_ = std::move(payload);
    has_qr_ = true;
}

void BaseModel::clear_qr_payload() {
    qr_payload_ = {};
    has_qr_ = false;
}

fido::CableState BaseModel::cable_state() const {
    return cable_state_;
}

void BaseModel::set_cable_state(fido::CableState state) {
    cable_state_ = state;
}

const std::string& BaseModel::cable_status() const {
    return cable_status_;
}

void BaseModel::set_cable_status(std::string status) {
    cable_status_ = std::move(status);
}

} // namespace model
