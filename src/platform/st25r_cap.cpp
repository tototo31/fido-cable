/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#include "st25r_cap.h"

#if !USE_DESKTOP
#include "st25r/cap_spi_overlay.hpp"
#include "st25r/cardputerzero_cap_power.hpp"
#include "st25r/iso_dep.hpp"
#include "st25r/linux_gpio_line.hpp"
#include "st25r/linux_spi_device.hpp"
#include "st25r/nfc_types.hpp"
#include "st25r/st25r3916_driver.hpp"
#endif

#include <atomic>
#include <cerrno>
#include <chrono>
#include <memory>
#include <system_error>
#include <thread>

namespace platform {

#if !USE_DESKTOP
namespace {

class CapTransport final : public st25r::St25r3916Transport {
public:
    CapTransport(st25r::LinuxSpiDevice& spi, st25r::LinuxGpioLine& interrupt)
        : spi_(spi), interrupt_(interrupt) {}

    void transfer(const uint8_t* transmit, uint8_t* receive, std::size_t size) override {
        spi_.transfer(transmit, receive, size);
    }

    bool interruptAsserted() const override { return interrupt_.value(); }

    bool waitForInterrupt(std::chrono::milliseconds timeout, const st25r::CancellationToken& cancellation) override {
        const auto result = interrupt_.waitForRisingEdge(static_cast<int>(timeout.count()), cancellation.nativeFlag());
        if (result == st25r::LinuxGpioLine::WaitResult::Cancelled) {
            throw st25r::NfcCancelled{};
        }
        return result == st25r::LinuxGpioLine::WaitResult::RisingEdge;
    }

    void sleepFor(std::chrono::milliseconds duration, const st25r::CancellationToken& cancellation) override {
        const auto deadline = std::chrono::steady_clock::now() + duration;
        while (std::chrono::steady_clock::now() < deadline) {
            cancellation.throwIfCancellationRequested();
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }

private:
    st25r::LinuxSpiDevice& spi_;
    st25r::LinuxGpioLine& interrupt_;
};

}  // namespace

struct St25rCap::Impl {
    st25r::CardputerZeroCapPower power;
    st25r::LinuxSpiDevice spi;
    std::unique_ptr<st25r::LinuxGpioLine> interrupt;
    std::unique_ptr<CapTransport> transport;
    std::unique_ptr<st25r::St25r3916Driver> driver;
    std::unique_ptr<st25r::IsoDepSession> iso_dep;
    std::atomic_bool cancel{false};
    bool open{false};
};
#endif

St25rCap& St25rCap::instance() {
    static St25rCap cap;
    return cap;
}

St25rCap::~St25rCap() {
#if !USE_DESKTOP
    std::lock_guard lock(mutex_);
    close_locked();
#endif
}

bool St25rCap::supported() const {
#if USE_DESKTOP
    return false;
#else
    return true;
#endif
}

St25rCapSnapshot St25rCap::snapshot() const {
    std::lock_guard lock(mutex_);
    return snapshot_;
}

void St25rCap::set_exclusive(bool exclusive) {
    std::lock_guard lock(mutex_);
    exclusive_ = exclusive;
}

bool St25rCap::exclusive() const {
    std::lock_guard lock(mutex_);
    return exclusive_;
}

#if USE_DESKTOP

bool St25rCap::ensure_ready(std::string& error) {
    error = "ST25R cap unavailable";
    return false;
}

bool St25rCap::poll_fido(St25rCapSnapshot& snapshot, std::string& error) {
    snapshot = {};
    snapshot.supported = false;
    snapshot.detail = "unavailable";
    error = "ST25R cap unavailable";
    return false;
}

bool St25rCap::open_fido(std::string& error) {
    error = "ST25R cap unavailable";
    return false;
}

bool St25rCap::transceive_apdu(const std::vector<uint8_t>&, std::vector<uint8_t>& response, std::string& error) {
    response.clear();
    error = "ST25R cap unavailable";
    return false;
}

void St25rCap::close_fido() {}

#else

bool St25rCap::open_locked(std::string& error) {
    if (impl_ && impl_->open) {
        std::string power_error;
        if (!impl_->power.keep_enabled(power_error)) {
            error = power_error.empty() ? "Cap power enable failed" : power_error;
            return false;
        }
        return true;
    }
    close_locked();
    impl_ = new Impl();
    try {
        std::string overlay_error;
        if (!st25r::ensureCapSpiOverlay("/dev/spidev0.2", overlay_error, &impl_->cancel)) {
            error = overlay_error.empty() ? "Cap SPI overlay unavailable" : overlay_error;
            close_locked();
            return false;
        }

        impl_->interrupt = std::make_unique<st25r::LinuxGpioLine>("/dev/gpiochip0", 23, "fido-cable-st25r");
        impl_->interrupt->requestRisingEdge();

        std::string power_error;
        if (!impl_->power.enable(power_error, &impl_->cancel)) {
            error = power_error.empty() ? "Cap power enable failed" : power_error;
            close_locked();
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(100));

        st25r::LinuxSpiDevice::Config spi_config;
        spi_config.path = "/dev/spidev0.2";
        spi_config.speed_hz = 5000000;
        spi_config.mode = 1;
        spi_config.bits_per_word = 8;
        spi_config.no_kernel_cs = false;
        impl_->spi.open(spi_config);

        impl_->transport = std::make_unique<CapTransport>(impl_->spi, *impl_->interrupt);
        impl_->driver = std::make_unique<st25r::St25r3916Driver>(*impl_->transport);
        const st25r::CancellationToken token(impl_->cancel);
        const auto chip = impl_->driver->initialize(token);
        if ((chip.identity & 0xF8) != 0x28) {
            error = "unexpected ST25R3916 identity";
            close_locked();
            return false;
        }
        impl_->iso_dep = std::make_unique<st25r::IsoDepSession>(*impl_->driver);
        impl_->open = true;
        snapshot_.supported = true;
        snapshot_.reader_ready = true;
        snapshot_.identity = chip.identity;
        snapshot_.detail = "ST25R3916 ready";
        error.clear();
        return true;
    } catch (const std::system_error& ex) {
        if (ex.code().value() == EBUSY || ex.code().value() == EACCES) {
            error = "busy";
        } else {
            error = ex.what();
        }
        close_locked();
        return false;
    } catch (const std::exception& ex) {
        const std::string message = ex.what();
        if (message.find("busy") != std::string::npos || message.find("Busy") != std::string::npos ||
            message.find("Device or resource busy") != std::string::npos) {
            error = "busy";
        } else {
            error = message;
        }
        close_locked();
        return false;
    }
}

void St25rCap::close_locked() noexcept {
    fido_open_ = false;
    if (!impl_) {
        snapshot_.reader_ready = false;
        snapshot_.card_present = false;
        snapshot_.fido = false;
        return;
    }
    try {
        if (impl_->iso_dep) {
            impl_->iso_dep->reset();
        }
        if (impl_->driver) {
            impl_->driver->stop();
        }
        impl_->spi.close();
        if (impl_->interrupt) {
            impl_->interrupt->release();
        }
        impl_->power.disable();
    } catch (...) {
    }
    delete impl_;
    impl_ = nullptr;
    snapshot_.reader_ready = false;
    snapshot_.card_present = false;
    snapshot_.fido = false;
}

bool St25rCap::ensure_alive_locked(std::string& error) {
    if (!open_locked(error)) {
        return false;
    }
    try {
        const uint8_t identity = impl_->driver->icIdentity();
        if ((identity & 0xF8) == 0x28) {
            snapshot_.identity = identity;
            snapshot_.reader_ready = true;
            return true;
        }
    } catch (const std::exception&) {
    }
    close_locked();
    return open_locked(error);
}

bool St25rCap::ensure_ready(std::string& error) {
    std::lock_guard lock(mutex_);
    snapshot_.supported = true;
    return ensure_alive_locked(error);
}

bool St25rCap::poll_fido(St25rCapSnapshot& snapshot, std::string& error) {
    std::lock_guard lock(mutex_);
    snapshot_.supported = true;
    if (exclusive_ || fido_open_) {
        snapshot = snapshot_;
        return snapshot_.fido;
    }
    if (!ensure_alive_locked(error)) {
        snapshot_.reader_ready = false;
        snapshot_.card_present = false;
        snapshot_.fido = false;
        snapshot_.detail = error;
        snapshot_.generation++;
        snapshot = snapshot_;
        return false;
    }

    try {
        const st25r::CancellationToken token(impl_->cancel);
        st25r::St25r3916NfcATag tag;
        if (!impl_->driver->selectNfcA(tag, token)) {
            snapshot_.card_present = false;
            snapshot_.fido = false;
            snapshot_.uid.clear();
            snapshot_.detail = "no card";
            snapshot_.generation++;
            snapshot = snapshot_;
            error.clear();
            return false;
        }
        snapshot_.card_present = true;
        snapshot_.uid = tag.uid;
        if ((tag.sak & 0x20) == 0) {
            snapshot_.fido = false;
            snapshot_.detail = "not ISO-DEP";
            snapshot_.generation++;
            snapshot = snapshot_;
            error = "not ISO-DEP";
            impl_->driver->releaseNfcA(token);
            return false;
        }
        std::string iso_error;
        if (!impl_->iso_dep->activate(token, iso_error)) {
            snapshot_.fido = false;
            snapshot_.detail = iso_error;
            snapshot_.generation++;
            snapshot = snapshot_;
            error = iso_error;
            impl_->driver->releaseNfcA(token);
            return false;
        }
        const std::vector<uint8_t> select{
            0x00, 0xA4, 0x04, 0x00, 0x08, 0xA0, 0x00, 0x00, 0x06, 0x47, 0x2F, 0x00, 0x01};
        std::vector<uint8_t> response;
        if (!impl_->iso_dep->transceive(select, response, token, iso_error) || response.size() < 2) {
            snapshot_.fido = false;
            snapshot_.detail = iso_error.empty() ? "FIDO SELECT failed" : iso_error;
            snapshot_.generation++;
            snapshot = snapshot_;
            error = snapshot_.detail;
            impl_->iso_dep->reset();
            impl_->driver->releaseNfcA(token);
            return false;
        }
        uint16_t sw = static_cast<uint16_t>((response[response.size() - 2] << 8) | response[response.size() - 1]);
        if (sw != 0x9000 && ((sw >> 8) == 0x6C || sw == 0x6700)) {
            std::vector<uint8_t> select_le = select;
            select_le.push_back(0x00);
            if (impl_->iso_dep->transceive(select_le, response, token, iso_error) && response.size() >= 2) {
                sw = static_cast<uint16_t>((response[response.size() - 2] << 8) | response[response.size() - 1]);
            }
        }
        snapshot_.fido = sw == 0x9000 || (sw >> 8) == 0x61;
        snapshot_.detail = snapshot_.fido ? "FIDO card" : "FIDO applet not found";
        snapshot_.generation++;
        snapshot = snapshot_;
        impl_->iso_dep->reset();
        impl_->driver->releaseNfcA(token);
        error.clear();
        return snapshot_.fido;
    } catch (const std::exception& ex) {
        error = ex.what();
        close_locked();
        std::string recover_error;
        if (ensure_alive_locked(recover_error)) {
            try {
                const st25r::CancellationToken token(impl_->cancel);
                st25r::St25r3916NfcATag tag;
                if (impl_->driver->selectNfcA(tag, token) && (tag.sak & 0x20) != 0) {
                    snapshot_.card_present = true;
                    snapshot_.uid = tag.uid;
                    std::string iso_error;
                    if (impl_->iso_dep->activate(token, iso_error)) {
                        const std::vector<uint8_t> select{
                            0x00, 0xA4, 0x04, 0x00, 0x08, 0xA0, 0x00, 0x00, 0x06, 0x47, 0x2F, 0x00, 0x01};
                        std::vector<uint8_t> response;
                        if (impl_->iso_dep->transceive(select, response, token, iso_error) && response.size() >= 2) {
                            const uint16_t sw = static_cast<uint16_t>(
                                (response[response.size() - 2] << 8) | response[response.size() - 1]);
                            snapshot_.fido = sw == 0x9000 || (sw >> 8) == 0x61;
                            snapshot_.detail = snapshot_.fido ? "FIDO card" : "FIDO applet not found";
                            snapshot_.generation++;
                            snapshot = snapshot_;
                            impl_->iso_dep->reset();
                            impl_->driver->releaseNfcA(token);
                            error.clear();
                            return snapshot_.fido;
                        }
                    }
                    impl_->iso_dep->reset();
                    impl_->driver->releaseNfcA(token);
                } else if (impl_->driver) {
                    impl_->driver->releaseNfcA(token);
                }
            } catch (const std::exception& retry_ex) {
                error = retry_ex.what();
            }
        } else if (!recover_error.empty()) {
            error = recover_error;
        }
        snapshot_.reader_ready = impl_ && impl_->open;
        snapshot_.card_present = false;
        snapshot_.fido = false;
        snapshot_.detail = error;
        snapshot_.generation++;
        snapshot = snapshot_;
        return false;
    }
}

bool St25rCap::open_fido(std::string& error) {
    std::lock_guard lock(mutex_);
    for (int attempt = 0; attempt < 2; ++attempt) {
        if (!ensure_alive_locked(error)) {
            return false;
        }
        try {
            const st25r::CancellationToken token(impl_->cancel);
            st25r::St25r3916NfcATag tag;
            if (!impl_->driver->selectNfcA(tag, token)) {
                error = "no card";
                return false;
            }
            if ((tag.sak & 0x20) == 0) {
                error = "not ISO-DEP";
                impl_->driver->releaseNfcA(token);
                return false;
            }
            if (!impl_->iso_dep->activate(token, error)) {
                impl_->driver->releaseNfcA(token);
                if (attempt == 0) {
                    close_locked();
                    continue;
                }
                return false;
            }
            snapshot_.card_present = true;
            snapshot_.uid = tag.uid;
            fido_open_ = true;
            exclusive_ = true;
            error.clear();
            return true;
        } catch (const std::exception& ex) {
            error = ex.what();
            close_locked();
            if (attempt == 0) {
                continue;
            }
            return false;
        }
    }
    return false;
}

bool St25rCap::transceive_apdu(const std::vector<uint8_t>& apdu,
                               std::vector<uint8_t>& response,
                               std::string& error) {
    std::lock_guard lock(mutex_);
    if (!impl_ || !impl_->open || !impl_->iso_dep || !fido_open_) {
        error = "ST25R card not open";
        return false;
    }
    try {
        const st25r::CancellationToken token(impl_->cancel);
        return impl_->iso_dep->transceive(apdu, response, token, error);
    } catch (const std::exception& ex) {
        error = ex.what();
        return false;
    }
}

void St25rCap::close_fido() {
    std::lock_guard lock(mutex_);
    fido_open_ = false;
    exclusive_ = false;
    if (impl_ && impl_->iso_dep) {
        impl_->iso_dep->reset();
    }
    if (impl_ && impl_->driver) {
        try {
            impl_->driver->releaseNfcA(st25r::CancellationToken(impl_->cancel));
        } catch (...) {
        }
    }
}

#endif

}  // namespace platform
