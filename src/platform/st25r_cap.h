/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

namespace platform {

constexpr const char* kSt25rPath = "st25r:cap";

struct St25rCapSnapshot {
    bool supported{false};
    bool reader_ready{false};
    bool card_present{false};
    bool fido{false};
    uint8_t identity{0};
    std::vector<uint8_t> uid;
    std::string detail;
    uint64_t generation{0};
};

// Owns the Cap CC1101 ST25R3916 reader. Desktop builds report unsupported.
class St25rCap {
public:
    static St25rCap& instance();

    St25rCap(const St25rCap&) = delete;
    St25rCap& operator=(const St25rCap&) = delete;

    bool supported() const;
    bool ensure_ready(std::string& error);
    bool poll_fido(St25rCapSnapshot& snapshot, std::string& error);
    bool open_fido(std::string& error);
    bool transceive_apdu(const std::vector<uint8_t>& apdu, std::vector<uint8_t>& response, std::string& error);
    void close_fido();
    void set_exclusive(bool exclusive);
    bool exclusive() const;
    St25rCapSnapshot snapshot() const;

private:
    St25rCap() = default;
    ~St25rCap();

    mutable std::mutex mutex_;
    St25rCapSnapshot snapshot_{};
    bool exclusive_{false};
    bool fido_open_{false};

#if !USE_DESKTOP
    struct Impl;
    Impl* impl_{nullptr};
    bool open_locked(std::string& error);
    bool ensure_alive_locked(std::string& error);
    void close_locked() noexcept;
#endif
};

}  // namespace platform
