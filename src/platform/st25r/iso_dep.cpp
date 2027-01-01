/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#include "iso_dep.hpp"

#include <algorithm>
#include <array>

namespace platform::st25r {
namespace {

constexpr uint8_t kRats = 0xE0;
constexpr uint8_t kRatsParam = 0x80;  // FSDI=8 (256 bytes), CID=0
constexpr uint8_t kPcbIBlock = 0x02;
constexpr uint8_t kPcbChain = 0x10;
constexpr uint8_t kPcbRAck = 0xA2;
constexpr uint8_t kPcbSWtx = 0xF2;
constexpr size_t kMaxFrame = 256;
constexpr int kMaxWtx = 40;

uint16_t fsci_to_fsc(uint8_t fsci) {
    static constexpr uint16_t kTable[] = {16, 24, 32, 40, 48, 64, 96, 128, 256};
    if (fsci >= sizeof(kTable) / sizeof(kTable[0])) {
        return 32;
    }
    return kTable[fsci];
}

}  // namespace

IsoDepSession::IsoDepSession(St25r3916Driver& driver) : driver_(driver) {}

void IsoDepSession::reset() noexcept {
    active_ = false;
    block_number_ = 0;
    fsc_ = 32;
    fwi_ = 4;
}

std::chrono::milliseconds IsoDepSession::frame_wait() const {
    // FWT = 256 * 16 / fc * 2^FWI, fc = 13.56 MHz. Add a small margin.
    const uint32_t fwi = std::min<uint32_t>(fwi_, 14);
    const uint32_t microseconds = (302U * (1U << fwi));
    const uint32_t milliseconds = std::max<uint32_t>(20, (microseconds + 999) / 1000 + 10);
    return std::chrono::milliseconds(milliseconds);
}

bool IsoDepSession::activate(const CancellationToken& cancellation, std::string& error) {
    reset();
    const std::array<uint8_t, 2> rats{kRats, kRatsParam};
    std::array<uint8_t, 64> ats{};
    std::size_t ats_size = ats.size();
    if (!driver_.transceiveBytes(rats.data(), rats.size(), ats.data(), ats_size, std::chrono::milliseconds(30),
                                 cancellation) ||
        ats_size < 2) {
        error = "ISO-DEP RATS failed";
        return false;
    }
    if (ats[0] != ats_size) {
        // Some cards report TL that matches the FIFO length; accept either.
        if (ats[0] == 0 || ats[0] > ats_size) {
            error = "ISO-DEP ATS length invalid";
            return false;
        }
        ats_size = ats[0];
    }

    const uint8_t t0 = ats[1];
    fsc_ = fsci_to_fsc(static_cast<uint8_t>(t0 & 0x0F));
    size_t index = 2;
    if ((t0 & 0x10) != 0) {
        ++index;  // TA(1)
    }
    if ((t0 & 0x20) != 0) {
        if (index >= ats_size) {
            error = "ISO-DEP ATS truncated";
            return false;
        }
        fwi_ = static_cast<uint8_t>((ats[index] >> 4) & 0x0F);
        ++index;  // TB(1)
    }
    if ((t0 & 0x40) != 0) {
        ++index;  // TC(1)
    }
    (void)index;
    active_ = true;
    block_number_ = 0;
    error.clear();
    return true;
}

bool IsoDepSession::exchange_block(const std::vector<uint8_t>& block,
                                   std::vector<uint8_t>& response,
                                   const CancellationToken& cancellation,
                                   std::string& error) {
    std::array<uint8_t, kMaxFrame + 2> raw{};
    std::size_t raw_size = raw.size();
    if (!driver_.transceiveBytes(block.data(), block.size(), raw.data(), raw_size, frame_wait(), cancellation) ||
        raw_size == 0) {
        error = "ISO-DEP frame timeout";
        return false;
    }
    response.assign(raw.begin(), raw.begin() + static_cast<std::ptrdiff_t>(raw_size));
    return true;
}

bool IsoDepSession::transceive(const std::vector<uint8_t>& apdu,
                               std::vector<uint8_t>& response,
                               const CancellationToken& cancellation,
                               std::string& error) {
    response.clear();
    if (!active_) {
        error = "ISO-DEP not active";
        return false;
    }
    if (apdu.empty()) {
        error = "empty APDU";
        return false;
    }

    const size_t max_info = std::max<size_t>(1, static_cast<size_t>(fsc_) - 1);
    size_t offset = 0;
    while (offset < apdu.size()) {
        const size_t chunk = std::min(max_info, apdu.size() - offset);
        const bool chaining = offset + chunk < apdu.size();
        std::vector<uint8_t> i_block;
        i_block.reserve(1 + chunk);
        i_block.push_back(static_cast<uint8_t>(kPcbIBlock | block_number_ | (chaining ? kPcbChain : 0)));
        i_block.insert(i_block.end(), apdu.begin() + static_cast<std::ptrdiff_t>(offset),
                       apdu.begin() + static_cast<std::ptrdiff_t>(offset + chunk));

        std::vector<uint8_t> frame;
        if (!exchange_block(i_block, frame, cancellation, error)) {
            reset();
            return false;
        }

        int wtx_count = 0;
        while (!frame.empty() && (frame[0] & 0xF2) == kPcbSWtx) {
            if (++wtx_count > kMaxWtx) {
                error = "ISO-DEP WTX limit";
                reset();
                return false;
            }
            if (frame.size() < 2) {
                error = "ISO-DEP WTX truncated";
                reset();
                return false;
            }
            const uint8_t raw_wtxm = frame[1];
            uint8_t multiplier = static_cast<uint8_t>(raw_wtxm & 0x3F);
            if (multiplier == 0) {
                multiplier = 1;
            }
            const uint8_t reply_wtxm = static_cast<uint8_t>((raw_wtxm & 0xC0) | multiplier);
            std::vector<uint8_t> wtx_reply{kPcbSWtx, reply_wtxm};
            auto wait = frame_wait() * static_cast<int>(multiplier);
            if (wait < std::chrono::milliseconds(250)) {
                wait = std::chrono::milliseconds(250);
            }
            std::array<uint8_t, kMaxFrame + 2> raw{};
            std::size_t raw_size = raw.size();
            if (!driver_.transceiveBytes(wtx_reply.data(), wtx_reply.size(), raw.data(), raw_size, wait,
                                         cancellation) ||
                raw_size == 0) {
                error = "ISO-DEP WTX timeout";
                reset();
                return false;
            }
            frame.assign(raw.begin(), raw.begin() + static_cast<std::ptrdiff_t>(raw_size));
        }

        if (chaining) {
            if (frame.empty() || (frame[0] & 0xE2) != kPcbRAck) {
                error = "ISO-DEP chaining ACK missing";
                reset();
                return false;
            }
            block_number_ ^= 0x01;
            offset += chunk;
            continue;
        }

        std::vector<uint8_t> assembled;
        while (true) {
            if (frame.empty() || (frame[0] & 0xC2) != kPcbIBlock) {
                error = "ISO-DEP I-block missing";
                reset();
                return false;
            }
            assembled.insert(assembled.end(), frame.begin() + 1, frame.end());
            const bool more = (frame[0] & kPcbChain) != 0;
            block_number_ ^= 0x01;
            if (!more) {
                break;
            }
            std::vector<uint8_t> ack{static_cast<uint8_t>(kPcbRAck | block_number_)};
            if (!exchange_block(ack, frame, cancellation, error)) {
                reset();
                return false;
            }
            wtx_count = 0;
            while (!frame.empty() && (frame[0] & 0xF2) == kPcbSWtx) {
                if (++wtx_count > kMaxWtx || frame.size() < 2) {
                    error = "ISO-DEP WTX limit";
                    reset();
                    return false;
                }
                const uint8_t raw_wtxm = frame[1];
                uint8_t multiplier = static_cast<uint8_t>(raw_wtxm & 0x3F);
                if (multiplier == 0) {
                    multiplier = 1;
                }
                const uint8_t reply_wtxm = static_cast<uint8_t>((raw_wtxm & 0xC0) | multiplier);
                std::vector<uint8_t> wtx_reply{kPcbSWtx, reply_wtxm};
                auto wait = frame_wait() * static_cast<int>(multiplier);
                if (wait < std::chrono::milliseconds(250)) {
                    wait = std::chrono::milliseconds(250);
                }
                std::array<uint8_t, kMaxFrame + 2> raw{};
                std::size_t raw_size = raw.size();
                if (!driver_.transceiveBytes(wtx_reply.data(), wtx_reply.size(), raw.data(), raw_size, wait,
                                             cancellation) ||
                    raw_size == 0) {
                    error = "ISO-DEP WTX timeout";
                    reset();
                    return false;
                }
                frame.assign(raw.begin(), raw.begin() + static_cast<std::ptrdiff_t>(raw_size));
            }
        }
        response = std::move(assembled);
        offset = apdu.size();
    }
    error.clear();
    return true;
}

}  // namespace platform::st25r
