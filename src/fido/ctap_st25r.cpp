/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#include "ctap_st25r.h"

#include "st25r_cap.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <thread>

namespace fido {
namespace {

constexpr uint8_t kFidoAid[] = {0xA0, 0x00, 0x00, 0x06, 0x47, 0x2F, 0x00, 0x01};
constexpr size_t kShortApduChunk = 250;
constexpr uint16_t kSwSuccess = 0x9000;
constexpr uint16_t kSwUpdate = 0x9100;
constexpr uint8_t kSw1MoreData = 0x61;
constexpr auto kCborTimeout = std::chrono::seconds(30);
constexpr auto kGetResponsePoll = std::chrono::milliseconds(100);
constexpr size_t kMaxResponseBytes = 65536;

std::string sw_error_text(uint16_t sw) {
    char buf[40];
    std::snprintf(buf, sizeof(buf), "APDU failed SW=%04X", sw);
    return buf;
}

}  // namespace

bool is_st25r_path(const std::string& path) {
    const size_t prefix_len = std::strlen(kSt25rPathPrefix);
    return path.size() >= prefix_len && path.compare(0, prefix_len, kSt25rPathPrefix) == 0;
}

CtapSt25rDevice::~CtapSt25rDevice() {
    close();
}

bool CtapSt25rDevice::open(std::string& error) {
    close();
    if (!platform::St25rCap::instance().open_fido(error)) {
        return false;
    }
    open_ = true;
    if (!select_fido(error)) {
        close();
        return false;
    }
    return true;
}

void CtapSt25rDevice::close() {
    if (open_) {
        platform::St25rCap::instance().close_fido();
    }
    open_ = false;
}

bool CtapSt25rDevice::is_open() const {
    return open_;
}

bool CtapSt25rDevice::transmit(const std::vector<uint8_t>& apdu, std::vector<uint8_t>& recv, std::string& error) {
    recv.clear();
    if (!open_) {
        error = "device not open";
        return false;
    }
    if (!platform::St25rCap::instance().transceive_apdu(apdu, recv, error)) {
        return false;
    }
    if (recv.size() < 2) {
        error = "short APDU response";
        return false;
    }
    return true;
}

bool CtapSt25rDevice::exchange_apdu(uint8_t cla,
                                    uint8_t ins,
                                    uint8_t p1,
                                    uint8_t p2,
                                    const uint8_t* data,
                                    size_t data_len,
                                    bool with_le,
                                    std::vector<uint8_t>& response,
                                    uint16_t& sw,
                                    std::string& error) {
    response.clear();
    sw = 0;
    if (data_len > 0 && data == nullptr) {
        error = "invalid APDU data";
        return false;
    }

    size_t offset = 0;
    while (data_len - offset > kShortApduChunk) {
        std::vector<uint8_t> apdu;
        apdu.reserve(5 + kShortApduChunk);
        apdu.push_back(static_cast<uint8_t>(cla | 0x10));
        apdu.push_back(ins);
        apdu.push_back(p1);
        apdu.push_back(p2);
        apdu.push_back(static_cast<uint8_t>(kShortApduChunk));
        apdu.insert(apdu.end(), data + offset, data + offset + kShortApduChunk);

        std::vector<uint8_t> chunk_response;
        if (!transmit(apdu, chunk_response, error)) {
            return false;
        }
        const uint16_t chunk_sw = static_cast<uint16_t>(
            (static_cast<uint16_t>(chunk_response[chunk_response.size() - 2]) << 8) |
            chunk_response[chunk_response.size() - 1]);
        if (chunk_sw != kSwSuccess) {
            error = sw_error_text(chunk_sw);
            return false;
        }
        offset += kShortApduChunk;
    }

    std::vector<uint8_t> apdu;
    const size_t last_len = data_len - offset;
    apdu.reserve(6 + last_len);
    apdu.push_back(cla);
    apdu.push_back(ins);
    apdu.push_back(p1);
    apdu.push_back(p2);
    if (last_len > 0) {
        apdu.push_back(static_cast<uint8_t>(last_len));
        apdu.insert(apdu.end(), data + offset, data + data_len);
    }
    if (with_le) {
        apdu.push_back(0x00);
    }

    std::vector<uint8_t> raw;
    if (!transmit(apdu, raw, error)) {
        return false;
    }

    while (true) {
        sw = static_cast<uint16_t>((static_cast<uint16_t>(raw[raw.size() - 2]) << 8) | raw[raw.size() - 1]);
        response.insert(response.end(), raw.begin(), raw.end() - 2);
        if (response.size() > kMaxResponseBytes) {
            error = "APDU response too large";
            return false;
        }
        if ((sw >> 8) != kSw1MoreData) {
            return true;
        }

        const uint8_t le = static_cast<uint8_t>(sw & 0xFF);
        const std::vector<uint8_t> get_response{0x00, 0xC0, 0x00, 0x00, le};
        if (!transmit(get_response, raw, error)) {
            return false;
        }
    }
}

bool CtapSt25rDevice::select_fido(std::string& error) {
    std::vector<uint8_t> response;
    uint16_t sw = 0;
    if (!exchange_apdu(0x00, 0xA4, 0x04, 0x00, kFidoAid, sizeof(kFidoAid), false, response, sw, error)) {
        return false;
    }
    if (sw != kSwSuccess && ((sw >> 8) == 0x6C || sw == 0x6700)) {
        if (!exchange_apdu(0x00, 0xA4, 0x04, 0x00, kFidoAid, sizeof(kFidoAid), true, response, sw, error)) {
            return false;
        }
    }
    if (sw != kSwSuccess) {
        error = sw == 0x6A82 ? "FIDO applet not found" : sw_error_text(sw);
        return false;
    }
    return true;
}

bool CtapSt25rDevice::cbor(const std::vector<uint8_t>& request,
                           std::vector<uint8_t>& response,
                           std::string& error) {
    response.clear();
    if (!is_open()) {
        error = "device not open";
        return false;
    }
    if (request.empty()) {
        error = "empty CTAP request";
        return false;
    }

    const auto deadline = std::chrono::steady_clock::now() + kCborTimeout;
    std::vector<uint8_t> apdu_response;
    uint16_t sw = 0;
    if (!exchange_apdu(0x80, 0x10, 0x80, 0x00, request.data(), request.size(), true, apdu_response, sw, error)) {
        return false;
    }

    bool waited = false;
    while (sw == kSwUpdate) {
        if (std::chrono::steady_clock::now() >= deadline) {
            error = "CTAP NFC receive timeout";
            return false;
        }
        if (waited) {
            std::this_thread::sleep_for(kGetResponsePoll);
        }
        waited = true;
        if (!exchange_apdu(0x80, 0x11, 0x00, 0x00, nullptr, 0, true, apdu_response, sw, error)) {
            return false;
        }
    }

    if (sw != kSwSuccess) {
        error = sw_error_text(sw);
        return false;
    }
    if (apdu_response.empty()) {
        error = "empty CTAP response";
        return false;
    }
    response = std::move(apdu_response);
    return true;
}

bool st25r_card_is_fido(std::string& error) {
    platform::St25rCapSnapshot snapshot;
    return platform::St25rCap::instance().poll_fido(snapshot, error);
}

}  // namespace fido
