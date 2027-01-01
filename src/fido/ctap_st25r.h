/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace fido {

constexpr const char* kSt25rPathPrefix = "st25r:";

bool is_st25r_path(const std::string& path);

class CtapSt25rDevice {
public:
    CtapSt25rDevice() = default;
    ~CtapSt25rDevice();
    CtapSt25rDevice(const CtapSt25rDevice&) = delete;
    CtapSt25rDevice& operator=(const CtapSt25rDevice&) = delete;

    bool open(std::string& error);
    void close();
    bool is_open() const;
    bool cbor(const std::vector<uint8_t>& request, std::vector<uint8_t>& response, std::string& error);

private:
    bool transmit(const std::vector<uint8_t>& apdu, std::vector<uint8_t>& recv, std::string& error);
    bool exchange_apdu(uint8_t cla,
                       uint8_t ins,
                       uint8_t p1,
                       uint8_t p2,
                       const uint8_t* data,
                       size_t data_len,
                       bool with_le,
                       std::vector<uint8_t>& response,
                       uint16_t& sw,
                       std::string& error);
    bool select_fido(std::string& error);

    bool open_{false};
};

bool st25r_card_is_fido(std::string& error);

}  // namespace fido
