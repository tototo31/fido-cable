#pragma once

#include "ctap_hid.h"
#include "types.h"

#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <sys/types.h>
#include <thread>
#include <vector>

namespace fido {

// Hybrid CMHD session: after a browser QR is scanned, advertise proximity and
// proxy CTAP2 requests to a selected hidraw key, PC/SC FIDO card, or ST25R cap card.
class CableSession {
public:
    using StatusCallback = std::function<void(CableState state, const std::string& status)>;

    CableSession();
    ~CableSession();

    CableSession(const CableSession&) = delete;
    CableSession& operator=(const CableSession&) = delete;

    void set_status_callback(StatusCallback cb);
    void set_allow_mock(bool allow);

    bool start(const QrPayload& qr, const HidDeviceInfo& key, std::string& error);
    void stop();

    CableState state() const;
    std::string status_text() const;
    bool running() const;
    bool awaiting_pin() const;
    // -1 when the helper is not waiting for a PIN. Otherwise the digit count.
    int pin_length() const;

    // Collect USB-key PIN while the helper waits on the private PIN pipe.
    // Returns true if the key was consumed by PIN entry.
    bool handle_pin_key(uint32_t key);

    // Desktop/testing helper: inject a CTAP2 getInfo through the proxy path.
    bool mock_inject_get_info(std::string& error);

private:
    void set_awaiting_pin(bool awaiting);
    void refresh_pin_status();
    bool submit_pin_buffer();
    bool send_pin_to_helper(std::string& pin);
    void clear_pin_buffer();
    void worker_main(QrPayload qr, HidDeviceInfo key);
    void set_state(CableState state, const std::string& status);
    bool proxy_request(CtapHidDevice& device,
                       const std::vector<uint8_t>& request,
                       std::vector<uint8_t>& response,
                       std::string& error);
    bool spawn_live_helper(const QrPayload& qr, const HidDeviceInfo& key, std::string& error);
    void pump_helper_output();
    void stop_helper();

    mutable std::mutex mutex_;
    std::mutex device_mutex_;
    StatusCallback status_cb_;
    CableState state_{CableState::Idle};
    std::string status_{"Idle"};
    std::atomic<bool> stop_{false};
    std::atomic<bool> running_{false};
    bool allow_mock_{true};
    std::thread worker_;
    CtapHidDevice device_;
    QrPayload qr_;

    pid_t helper_pid_{-1};
    int helper_stdout_fd_{-1};
    int helper_pin_write_fd_{-1};
    std::string helper_log_;

    bool awaiting_pin_{false};
    std::string pin_buffer_;
};

} // namespace fido
