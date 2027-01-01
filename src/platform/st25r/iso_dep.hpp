/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include "nfc_types.hpp"
#include "st25r3916_driver.hpp"

#include <chrono>
#include <cstdint>
#include <string>
#include <vector>

namespace platform::st25r {

class IsoDepSession {
public:
    explicit IsoDepSession(St25r3916Driver& driver);

    bool activate(const CancellationToken& cancellation, std::string& error);
    bool transceive(const std::vector<uint8_t>& apdu,
                    std::vector<uint8_t>& response,
                    const CancellationToken& cancellation,
                    std::string& error);
    void reset() noexcept;
    bool active() const noexcept { return active_; }

private:
    bool exchange_block(const std::vector<uint8_t>& block,
                        std::vector<uint8_t>& response,
                        const CancellationToken& cancellation,
                        std::string& error);
    std::chrono::milliseconds frame_wait() const;

    St25r3916Driver& driver_;
    bool active_{false};
    uint8_t block_number_{0};
    uint16_t fsc_{32};
    uint8_t fwi_{4};
};

}  // namespace platform::st25r
