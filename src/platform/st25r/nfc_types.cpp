/* Adapted from CardputerZero/Cap-CC1101-NFC (MIT). Portions derived from M5Stack M5Unit-NFC. */
#include "nfc_types.hpp"

#include <iomanip>
#include <sstream>

namespace platform::st25r {

std::string bytesToHex(const std::vector<uint8_t>& bytes, const char* separator) {
    if (bytes.empty()) {
        return "--";
    }

    std::ostringstream stream;
    stream << std::uppercase << std::hex << std::setfill('0');
    for (std::size_t index = 0; index < bytes.size(); ++index) {
        if (index != 0 && separator) {
            stream << separator;
        }
        stream << std::setw(2) << static_cast<unsigned>(bytes[index]);
    }
    return stream.str();
}

}  // namespace platform::st25r
