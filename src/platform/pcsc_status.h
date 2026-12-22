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
    // ATR from the status poll, when the reader reported one. Empty if the slot has no card.
    std::vector<uint8_t> atr;
};

struct PcscSnapshot {
    PcscAvailability availability{PcscAvailability::Unsupported};
    std::string detail;
    std::vector<PcscReader> readers;
    // Bumps on every stored poll so the UI can ignore a duplicate read of the same result.
    uint64_t generation{0};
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
// Invoked on the worker thread after each stored poll. Must not block or touch LVGL.
using PcscSnapshotHandler = void (*)(void* user);

// Polls pcscd off the UI thread. snapshot() is a copy of the latest result.
// Desktop builds report Unsupported and do not pretend a reader is attached.
// Device builds require libpcsclite and pcscd.
// The worker does not start until start(), so handlers can be registered first.
class PcscMonitor {
public:
    PcscMonitor();
    ~PcscMonitor();

    PcscMonitor(const PcscMonitor&) = delete;
    PcscMonitor& operator=(const PcscMonitor&) = delete;

    PcscSnapshot snapshot() const;
    void start();
    void shutdown();
    void set_snapshot_handler(PcscSnapshotHandler handler, void* user);
    void set_interrogate_handler(PcscInterrogateHandler handler, void* user);
    // Empty reader_name reads the first present card. A name reads that reader.
    void request_interrogate(const std::string& reader_name = {});

private:
    void thread_main();
    void release_context();
    bool ensure_context(PcscSnapshot& snap);
    PcscSnapshot query_once();
    // Stores snap, bumps generation, and notifies the snapshot handler.
    // Returns false when the monitor is stopping.
    bool store_snapshot(PcscSnapshot snap);
    PcscInterrogation interrogate_present_card(const std::string& preferred_reader);

    mutable std::mutex mutex_;
    std::condition_variable cv_;
    bool stop_{false};
    bool interrogate_requested_{false};
    std::string interrogate_reader_;
    PcscSnapshotHandler snapshot_handler_{nullptr};
    void* snapshot_user_{nullptr};
    PcscInterrogateHandler interrogate_handler_{nullptr};
    void* interrogate_user_{nullptr};
    PcscSnapshot latest_{};
    uint64_t generation_{0};
    long pcsc_context_{0};
    bool pcsc_context_open_{false};
    std::thread thread_;
};

} // namespace platform
