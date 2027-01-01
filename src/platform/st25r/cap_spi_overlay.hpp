/* Adapted from CardputerZero/Cap-CC1101-NFC (MIT). Portions derived from M5Stack M5Unit-NFC. */
#pragma once

#include <atomic>
#include <string>

namespace platform::st25r {

bool ensureCapSpiOverlay(const std::string& expectedDevice, std::string& error,
                         const std::atomic_bool* cancel = nullptr);

}  // namespace platform::st25r
