#include "ctap_hid.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <thread>
#include <unistd.h>

#if defined(__linux__)
#include <poll.h>
#endif

namespace fido {
namespace {

void write_u32_be(uint8_t* out, uint32_t value) {
    out[0] = static_cast<uint8_t>((value >> 24) & 0xFF);
    out[1] = static_cast<uint8_t>((value >> 16) & 0xFF);
    out[2] = static_cast<uint8_t>((value >> 8) & 0xFF);
    out[3] = static_cast<uint8_t>(value & 0xFF);
}

uint32_t read_u32_be(const uint8_t* in) {
    return (static_cast<uint32_t>(in[0]) << 24) | (static_cast<uint32_t>(in[1]) << 16) |
           (static_cast<uint32_t>(in[2]) << 8) | static_cast<uint32_t>(in[3]);
}

} // namespace

std::string ctap_status_text(uint8_t code) {
    const char* phrase = nullptr;
    switch (code) {
    case 0x01:
        phrase = "Command not supported";
        break;
    case 0x02:
        phrase = "Invalid parameter";
        break;
    case 0x03:
        phrase = "Invalid length";
        break;
    case 0x04:
        phrase = "Message out of sequence";
        break;
    case 0x05:
        phrase = "Key timed out";
        break;
    case 0x06:
        phrase = "Key is busy";
        break;
    case 0x0A:
        phrase = "Channel lock required";
        break;
    case 0x0B:
        phrase = "Wrong channel";
        break;
    case 0x11:
        phrase = "Unexpected data type";
        break;
    case 0x12:
        phrase = "Could not parse request";
        break;
    case 0x14:
        phrase = "Missing field";
        break;
    case 0x15:
        phrase = "Limit exceeded";
        break;
    case 0x16:
        phrase = "Extension not supported";
        break;
    case 0x17:
        phrase = "Fingerprint storage full";
        break;
    case 0x18:
        phrase = "Blob storage full";
        break;
    case 0x19:
        phrase = "Passkey already on key";
        break;
    case 0x21:
        phrase = "Key still processing";
        break;
    case 0x22:
        phrase = "Credential not valid";
        break;
    case 0x23:
        phrase = "Waiting on the key";
        break;
    case 0x24:
        phrase = "Operation in progress";
        break;
    case 0x25:
        phrase = "Nothing to cancel";
        break;
    case 0x26:
        phrase = "Algorithm not supported";
        break;
    case 0x27:
        phrase = "Key denied the request";
        break;
    case 0x28:
        phrase = "Key storage is full";
        break;
    case 0x29:
        phrase = "Key is not busy";
        break;
    case 0x2A:
        phrase = "No operation pending";
        break;
    case 0x2B:
        phrase = "Option not supported";
        break;
    case 0x2C:
        phrase = "Option not valid";
        break;
    case 0x2D:
        phrase = "Touch was cancelled";
        break;
    case 0x2E:
        phrase = "No passkey for this site";
        break;
    case 0x2F:
        phrase = "Touch timed out";
        break;
    case 0x30:
        phrase = "Not allowed";
        break;
    case 0x31:
        phrase = "Wrong PIN";
        break;
    case 0x32:
        phrase = "PIN blocked, too many tries";
        break;
    case 0x33:
        phrase = "PIN check failed";
        break;
    case 0x34:
        phrase = "PIN checks are blocked";
        break;
    case 0x35:
        phrase = "No PIN set on this key";
        break;
    case 0x36:
        phrase = "PIN required";
        break;
    case 0x37:
        phrase = "PIN rejected by key policy";
        break;
    case 0x38:
        phrase = "PIN session expired";
        break;
    case 0x39:
        phrase = "Request too large";
        break;
    case 0x3A:
        phrase = "Timed out waiting for key";
        break;
    case 0x3B:
        phrase = "Touch the key";
        break;
    case 0x3C:
        phrase = "Verification is blocked";
        break;
    case 0x3D:
        phrase = "Integrity check failed";
        break;
    case 0x3E:
        phrase = "Unknown subcommand";
        break;
    case 0x3F:
        phrase = "Verification failed";
        break;
    case 0x40:
        phrase = "Permission denied";
        break;
    case 0x7F:
        phrase = "Unspecified key error";
        break;
    default:
        if (code >= 0xE0 && code <= 0xEF) {
            phrase = "Extension error";
        } else if (code >= 0xF0) {
            phrase = "Vendor key error";
        } else {
            phrase = "Unrecognized error";
        }
        break;
    }
    char buf[80];
    std::snprintf(buf, sizeof(buf), "%s (0x%02x)", phrase, code);
    return buf;
}

static const char* hid_cmd_name(uint8_t cmd) {
    switch (cmd & 0x7F) {
    case kCtapHidCmdPing:
        return "ping";
    case 0x03:
        return "msg";
    case 0x04:
        return "lock";
    case kCtapHidCmdInit:
        return "init";
    case kCtapHidCmdWink:
        return "wink";
    case kCtapHidCmdCbor:
        return "cbor";
    case kCtapHidCmdCancel:
        return "cancel";
    case kCtapHidCmdKeepalive:
        return "keepalive";
    case kCtapHidCmdError:
        return "error";
    default:
        return nullptr;
    }
}

CtapHidDevice::~CtapHidDevice() {
    close();
}

bool CtapHidDevice::open(const HidDeviceInfo& device, std::string& error) {
    close();
    info_ = device;
    mock_ = device.mock;
    cid_ = kBroadcastCid;

    if (mock_) {
        return true;
    }

#if defined(__linux__)
    fd_ = ::open(device.path.c_str(), O_RDWR);
    if (fd_ < 0) {
        error = "Failed to open " + device.path;
        return false;
    }
    return init_channel(error);
#else
    error = "hidraw is only supported on Linux";
    return false;
#endif
}

void CtapHidDevice::close() {
    if (fd_ >= 0) {
        ::close(fd_);
        fd_ = -1;
    }
    mock_ = false;
    cid_ = kBroadcastCid;
}

bool CtapHidDevice::is_open() const {
    return mock_ || fd_ >= 0;
}

bool CtapHidDevice::init_channel(std::string& error) {
    std::vector<uint8_t> nonce(8);
    for (size_t i = 0; i < nonce.size(); ++i) {
        nonce[i] = static_cast<uint8_t>(0xA0 + i);
    }
    std::vector<uint8_t> response;
    if (!exchange(kCtapHidCmdInit, nonce, response, error)) {
        return false;
    }
    if (response.size() < 17) {
        error = "INIT response too short";
        return false;
    }
    if (std::memcmp(response.data(), nonce.data(), nonce.size()) != 0) {
        error = "INIT nonce mismatch";
        return false;
    }
    cid_ = read_u32_be(response.data() + 8);
    return true;
}

bool CtapHidDevice::write_report(const uint8_t* data, size_t size, std::string& error) {
#if defined(__linux__)
    uint8_t report[kHidReportSize + 1] = {};
    report[0] = 0;
    std::memcpy(report + 1, data, std::min(size, kHidReportSize));
    const ssize_t written = ::write(fd_, report, sizeof(report));
    if (written < 0) {
        error = "hidraw write failed";
        return false;
    }
    return true;
#else
    (void)data;
    (void)size;
    error = "hidraw write unsupported";
    return false;
#endif
}

bool CtapHidDevice::read_report(uint8_t* data, size_t size, int timeout_ms, std::string& error) {
#if defined(__linux__)
    pollfd pfd{};
    pfd.fd = fd_;
    pfd.events = POLLIN;
    const int ready = ::poll(&pfd, 1, timeout_ms);
    if (ready == 0) {
        error = "hidraw read timeout";
        return false;
    }
    if (ready < 0) {
        error = "hidraw poll failed";
        return false;
    }

    uint8_t report[kHidReportSize + 1] = {};
    const ssize_t n = ::read(fd_, report, sizeof(report));
    if (n <= 0) {
        error = "hidraw short read";
        return false;
    }
    // Drivers may include a leading report ID (65 bytes) or omit it (64 bytes).
    if (n == static_cast<ssize_t>(kHidReportSize + 1)) {
        std::memcpy(data, report + 1, size);
        return true;
    }
    if (n >= static_cast<ssize_t>(kHidReportSize)) {
        std::memcpy(data, report, size);
        return true;
    }
    if (static_cast<size_t>(n) <= size) {
        std::memcpy(data, report, static_cast<size_t>(n));
        return true;
    }
    error = "hidraw short read";
    return false;
#else
    (void)data;
    (void)size;
    (void)timeout_ms;
    error = "hidraw read unsupported";
    return false;
#endif
}

bool CtapHidDevice::send_frames(uint8_t cmd, const std::vector<uint8_t>& payload, std::string& error) {
    uint8_t frame[kHidReportSize] = {};
    write_u32_be(frame, cid_);
    frame[4] = static_cast<uint8_t>((cmd & 0x7F) | kCtapHidTypeInit);
    frame[5] = static_cast<uint8_t>((payload.size() >> 8) & 0xFF);
    frame[6] = static_cast<uint8_t>(payload.size() & 0xFF);

    size_t offset = 0;
    const size_t first_capacity = kHidReportSize - 7;
    const size_t first_copy = std::min(first_capacity, payload.size());
    if (first_copy > 0) {
        std::memcpy(frame + 7, payload.data(), first_copy);
        offset = first_copy;
    }
    if (!write_report(frame, kHidReportSize, error)) {
        return false;
    }

    uint8_t seq = 0;
    while (offset < payload.size()) {
        std::memset(frame, 0, sizeof(frame));
        write_u32_be(frame, cid_);
        frame[4] = seq++;
        const size_t capacity = kHidReportSize - 5;
        const size_t copy = std::min(capacity, payload.size() - offset);
        std::memcpy(frame + 5, payload.data() + offset, copy);
        offset += copy;
        if (!write_report(frame, kHidReportSize, error)) {
            return false;
        }
    }
    return true;
}

bool CtapHidDevice::recv_frames(uint8_t expected_cmd, std::vector<uint8_t>& payload, std::string& error) {
    payload.clear();
    size_t expected = 0;
    size_t got = 0;
    uint8_t next_seq = 0;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);

    while (std::chrono::steady_clock::now() < deadline) {
        uint8_t frame[kHidReportSize] = {};
        std::string read_error;
        if (!read_report(frame, kHidReportSize, 1000, read_error)) {
            continue;
        }
        const uint32_t cid = read_u32_be(frame);
        if (cid != cid_ && cid_ != kBroadcastCid) {
            continue;
        }

        if (frame[4] & kCtapHidTypeInit) {
            const uint8_t cmd = static_cast<uint8_t>(frame[4] & 0x7F);
            const uint8_t want = static_cast<uint8_t>(expected_cmd & 0x7F);
            if (cmd == kCtapHidCmdKeepalive) {
                continue;
            }
            if (cmd == kCtapHidCmdError) {
                const uint8_t code = (kHidReportSize > 7) ? frame[7] : 0;
                error = ctap_status_text(code);
                return false;
            }
            if (cmd != want) {
                const char* got = hid_cmd_name(cmd);
                const char* expected = hid_cmd_name(want);
                char buf[96];
                if (got && expected) {
                    std::snprintf(buf,
                                  sizeof(buf),
                                  "Unexpected %s (0x%02x), expected %s (0x%02x)",
                                  got,
                                  cmd,
                                  expected,
                                  want);
                } else {
                    std::snprintf(buf,
                                  sizeof(buf),
                                  "Unexpected key message 0x%02x, expected 0x%02x",
                                  cmd,
                                  want);
                }
                error = buf;
                return false;
            }
            expected = (static_cast<size_t>(frame[5]) << 8) | frame[6];
            payload.resize(expected);
            const size_t copy = std::min(expected, kHidReportSize - 7);
            if (copy > 0) {
                std::memcpy(payload.data(), frame + 7, copy);
            }
            got = copy;
            next_seq = 0;
            if (got >= expected) {
                return true;
            }
            continue;
        }

        if (payload.empty()) {
            continue;
        }
        if (frame[4] != next_seq) {
            error = "CTAPHID sequence mismatch";
            return false;
        }
        ++next_seq;
        const size_t copy = std::min(payload.size() - got, kHidReportSize - 5);
        std::memcpy(payload.data() + got, frame + 5, copy);
        got += copy;
        if (got >= expected) {
            return true;
        }
    }

    error = "CTAPHID receive timeout";
    return false;
}

bool CtapHidDevice::exchange(uint8_t cmd,
                             const std::vector<uint8_t>& request,
                             std::vector<uint8_t>& response,
                             std::string& error) {
    if (!is_open()) {
        error = "device not open";
        return false;
    }

    if (mock_) {
        if ((cmd & 0x7F) == kCtapHidCmdInit) {
            response = request;
            response.insert(response.end(), {0x11, 0x22, 0x33, 0x44, 0x02, 0x01, 0x00, 0x01, 0x00});
            cid_ = 0x11223344;
            return true;
        }
        if ((cmd & 0x7F) == kCtapHidCmdCbor) {
            // CTAP2 getInfo success payload with versions + aaguid + options.
            response = {
                0x00, // CTAP status OK
                0xA3, // map(3)
                0x01, // versions
                0x82, // array(2)
                0x68, 'F', 'I', 'D', 'O', '_', '2', '_', '0',
                0x68, 'F', 'I', 'D', 'O', '_', '2', '_', '1',
                0x03, // aaguid
                0x50, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88, 0x99, 0xAA, 0xBB, 0xCC, 0xDD,
                0xEE, 0xFF, 0x00,
                0x04, // options
                0xA2, 0x62, 'r', 'k', 0xF5, 0x62, 'u', 'v', 0xF5,
            };
            return true;
        }
        error = "unsupported mock command";
        return false;
    }

    if ((cmd & 0x7F) != kCtapHidCmdInit && cid_ == kBroadcastCid) {
        if (!init_channel(error)) {
            return false;
        }
    }

    if (!send_frames(cmd, request, error)) {
        return false;
    }
    return recv_frames(cmd, response, error);
}

} // namespace fido
