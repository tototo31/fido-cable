/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <condition_variable>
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

private:
    void thread_main();
    void release_context();
    bool ensure_context(PcscSnapshot& snap);
    PcscSnapshot query_once();

    mutable std::mutex mutex_;
    std::condition_variable cv_;
    bool stop_{false};
    PcscSnapshot latest_{};
    long pcsc_context_{0};
    bool pcsc_context_open_{false};
    std::thread thread_;
};

} // namespace platform
