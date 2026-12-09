/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace platform {

enum class PcscAvailability {
    Unsupported,
    DaemonDown,
    Ready,
    Error,
};

enum class PcscCardState {
    Empty,
    Present,
    Mute,
    Offline,
};

struct PcscReader {
    std::string name;
    PcscCardState state{PcscCardState::Empty};
};

struct PcscSnapshot {
    PcscAvailability availability{PcscAvailability::Unsupported};
    std::string detail;
    std::vector<PcscReader> readers;
};

// Result of one shared T=0/T=1 connect plus SCardStatus. No APDUs are sent.
struct PcscInterrogation {
    enum class Status {
        Unsupported,
        NoCard,
        Busy,
        Ok,
        Error,
    };

    Status status{Status::Unsupported};
    std::string reader;
    std::vector<uint8_t> atr;
    int protocol{0};
    std::string detail;
};

using PcscInterrogateHandler = void (*)(const PcscInterrogation& result, void* user);

// Polls pcscd off the UI thread. snapshot() is a copy of the latest result.
// Desktop builds, and device builds without libpcsclite, report Unsupported
// and do not pretend a reader is attached.
class PcscMonitor {
public:
    PcscMonitor();
    ~PcscMonitor();

    PcscMonitor(const PcscMonitor&) = delete;
    PcscMonitor& operator=(const PcscMonitor&) = delete;

    PcscSnapshot snapshot() const;
    void shutdown();
    void set_interrogate_handler(PcscInterrogateHandler handler, void* user);
    void request_interrogate();

private:
    void thread_main();
    void release_context();
    bool ensure_context(PcscSnapshot& snap);
    PcscSnapshot query_once();
    PcscInterrogation interrogate_present_card();

    mutable std::mutex mutex_;
    std::condition_variable cv_;
    bool stop_{false};
    bool interrogate_requested_{false};
    PcscInterrogateHandler interrogate_handler_{nullptr};
    void* interrogate_user_{nullptr};
    PcscSnapshot latest_{};
    long pcsc_context_{0};
    bool pcsc_context_open_{false};
    std::thread thread_;
};

} // namespace platform
