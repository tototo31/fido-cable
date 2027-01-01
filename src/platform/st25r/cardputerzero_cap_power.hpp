/* Adapted from CardputerZero/Cap-CC1101-NFC (MIT). Portions derived from M5Stack M5Unit-NFC. */
#pragma once

#include <atomic>
#include <memory>
#include <string>
#include <vector>

namespace platform::st25r {

class CardputerZeroCapPower {
public:
    CardputerZeroCapPower();
    ~CardputerZeroCapPower();

    CardputerZeroCapPower(const CardputerZeroCapPower&)            = delete;
    CardputerZeroCapPower& operator=(const CardputerZeroCapPower&) = delete;
    CardputerZeroCapPower(CardputerZeroCapPower&&)                 = delete;
    CardputerZeroCapPower& operator=(CardputerZeroCapPower&&)      = delete;

    bool enable(std::string& error, const std::atomic_bool* cancel = nullptr);
    // Re-assert GPIO26 and EXT5V if another process dropped the shared Cap rails.
    bool keep_enabled(std::string& error);
    // Release GPIO ownership without cutting the Cap's shared SPI I/O supply.
    void disable() noexcept;
    bool enabled() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> _impl;

    static bool runPinctrl(const std::vector<std::string>& arguments, std::string& error,
                           const std::atomic_bool* cancel);
};

}  // namespace platform::st25r
