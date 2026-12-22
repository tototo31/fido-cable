#pragma once

#include "types.h"

#include <cstdint>
#include <string>
#include <vector>

namespace fido {

// Short reason for a CTAP status byte, including the code: "Wrong PIN (0x31)".
std::string ctap_status_text(uint8_t code);

class CtapHidDevice {
public:
    CtapHidDevice() = default;
    ~CtapHidDevice();

    CtapHidDevice(const CtapHidDevice&) = delete;
    CtapHidDevice& operator=(const CtapHidDevice&) = delete;

    bool open(const HidDeviceInfo& device, std::string& error);
    void close();
    bool is_open() const;
    bool is_mock() const { return mock_; }
    const HidDeviceInfo& info() const { return info_; }

    bool exchange(uint8_t cmd, const std::vector<uint8_t>& request, std::vector<uint8_t>& response,
                  std::string& error);

private:
    bool init_channel(std::string& error);
    bool write_report(const uint8_t* data, size_t size, std::string& error);
    bool read_report(uint8_t* data, size_t size, int timeout_ms, std::string& error);
    bool send_frames(uint8_t cmd, const std::vector<uint8_t>& payload, std::string& error);
    bool recv_frames(uint8_t expected_cmd, std::vector<uint8_t>& payload, std::string& error);

    int fd_{-1};
    bool mock_{false};
    uint32_t cid_{kBroadcastCid};
    HidDeviceInfo info_;
};

} // namespace fido
