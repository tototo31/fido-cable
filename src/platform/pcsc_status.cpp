/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#include "pcsc_status.h"

#include <chrono>
#include <cstring>
#include <exception>
#include <filesystem>
#include <sstream>
#include <utility>

#if !USE_DESKTOP && defined(HAVE_PCSCLITE) && HAVE_PCSCLITE
#include "pcsclite_abi.h"
#endif

namespace platform {
namespace {

#if !USE_DESKTOP && defined(HAVE_PCSCLITE) && HAVE_PCSCLITE

std::string code_text(long code) {
    std::ostringstream oss;
    oss << "0x" << std::hex << static_cast<unsigned long>(code);
    return oss.str();
}

bool daemon_down(pcsc_long code) {
    return code == PCSC_E_NO_SERVICE || code == PCSC_E_SERVICE_STOPPED;
}

bool socket_present() {
    std::error_code ec;
    return std::filesystem::exists("/run/pcscd/pcscd.comm", ec);
}

PcscCardState card_state(pcsc_dword event) {
    if ((event & PCSC_STATE_UNAVAILABLE) != 0) {
        return PcscCardState::Offline;
    }
    if ((event & PCSC_STATE_MUTE) != 0) {
        return PcscCardState::Mute;
    }
    if ((event & PCSC_STATE_PRESENT) != 0) {
        return PcscCardState::Present;
    }
    return PcscCardState::Empty;
}

#endif

} // namespace

PcscMonitor::PcscMonitor() {
#if USE_DESKTOP || !defined(HAVE_PCSCLITE) || !HAVE_PCSCLITE
    latest_.availability = PcscAvailability::Unsupported;
#if USE_DESKTOP
    latest_.detail = "unavailable";
#else
    latest_.detail = "libpcsclite not linked";
#endif
#else
    latest_.availability = PcscAvailability::DaemonDown;
    latest_.detail = "starting";
    thread_ = std::thread([this] { thread_main(); });
#endif
}

PcscMonitor::~PcscMonitor() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stop_ = true;
    }
    cv_.notify_all();
    if (thread_.joinable()) {
        thread_.join();
    }
}

PcscSnapshot PcscMonitor::snapshot() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return latest_;
}

void PcscMonitor::thread_main() {
#if !USE_DESKTOP && defined(HAVE_PCSCLITE) && HAVE_PCSCLITE
    while (true) {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (stop_) {
                break;
            }
        }

        PcscSnapshot snap;
        try {
            snap = query_once();
        } catch (const std::exception&) {
            release_context();
            snap.availability = PcscAvailability::Error;
            snap.detail = "query failed";
        }

        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (stop_) {
                break;
            }
            latest_ = std::move(snap);
        }

        std::unique_lock<std::mutex> lock(mutex_);
        if (cv_.wait_for(lock, std::chrono::seconds(1), [this] { return stop_; })) {
            break;
        }
    }
    release_context();
#else
    return;
#endif
}

void PcscMonitor::release_context() {
#if !USE_DESKTOP && defined(HAVE_PCSCLITE) && HAVE_PCSCLITE
    if (!pcsc_context_open_) {
        return;
    }
    SCardReleaseContext(static_cast<pcsc_context>(pcsc_context_));
    pcsc_context_ = 0;
    pcsc_context_open_ = false;
#endif
}

bool PcscMonitor::ensure_context(PcscSnapshot& snap) {
#if !USE_DESKTOP && defined(HAVE_PCSCLITE) && HAVE_PCSCLITE
    if (pcsc_context_open_) {
        if (SCardIsValidContext(static_cast<pcsc_context>(pcsc_context_)) == PCSC_S_SUCCESS) {
            return true;
        }
        release_context();
    }

    pcsc_context context = 0;
    const pcsc_long rc = SCardEstablishContext(PCSC_SCOPE_SYSTEM, nullptr, nullptr, &context);
    if (daemon_down(rc)) {
        snap.availability = PcscAvailability::DaemonDown;
        snap.detail = "no service";
        return false;
    }
    if (rc != PCSC_S_SUCCESS) {
        snap.availability = PcscAvailability::Error;
        snap.detail = code_text(rc);
        return false;
    }
    pcsc_context_ = context;
    pcsc_context_open_ = true;
    return true;
#else
    (void)snap;
    return false;
#endif
}

PcscSnapshot PcscMonitor::query_once() {
    PcscSnapshot snap;
#if !USE_DESKTOP && defined(HAVE_PCSCLITE) && HAVE_PCSCLITE
    if (!socket_present()) {
        release_context();
        snap.availability = PcscAvailability::DaemonDown;
        snap.detail = "socket missing";
        return snap;
    }
    if (!ensure_context(snap)) {
        return snap;
    }

    std::vector<char> buffer(4096, '\0');
    pcsc_dword length = static_cast<pcsc_dword>(buffer.size());
    pcsc_long rc = SCardListReaders(static_cast<pcsc_context>(pcsc_context_), nullptr, buffer.data(), &length);
    if (rc == PCSC_E_INSUFFICIENT_BUFFER && length > 0 && length < (1024 * 1024)) {
        buffer.assign(static_cast<size_t>(length), '\0');
        rc = SCardListReaders(static_cast<pcsc_context>(pcsc_context_), nullptr, buffer.data(), &length);
    }
    if (daemon_down(rc)) {
        release_context();
        snap.availability = PcscAvailability::DaemonDown;
        snap.detail = "no service";
        return snap;
    }
    if (rc == PCSC_E_NO_READERS_AVAILABLE) {
        snap.availability = PcscAvailability::Ready;
        snap.detail = "no readers";
        return snap;
    }
    if (rc != PCSC_S_SUCCESS) {
        snap.availability = PcscAvailability::Error;
        snap.detail = code_text(rc);
        return snap;
    }

    std::vector<const char*> names;
    if (length > 0 && length <= buffer.size()) {
        const char* cursor = buffer.data();
        const char* end = buffer.data() + length;
        while (cursor < end && *cursor != '\0') {
            names.push_back(cursor);
            cursor += std::strlen(cursor) + 1;
        }
    }
    if (names.empty()) {
        snap.availability = PcscAvailability::Ready;
        snap.detail = "no readers";
        return snap;
    }

    std::vector<pcsc_reader_state> states(names.size());
    for (size_t i = 0; i < names.size(); ++i) {
        states[i].szReader = names[i];
        states[i].dwCurrentState = PCSC_STATE_UNAWARE;
    }
    rc = SCardGetStatusChange(static_cast<pcsc_context>(pcsc_context_),
                              0,
                              states.data(),
                              static_cast<pcsc_dword>(states.size()));
    if (daemon_down(rc)) {
        release_context();
        snap.availability = PcscAvailability::DaemonDown;
        snap.detail = "no service";
        return snap;
    }

    snap.availability = PcscAvailability::Ready;
    snap.readers.reserve(names.size());
    if (rc != PCSC_S_SUCCESS) {
        snap.detail = rc == PCSC_E_TIMEOUT ? "timeout" : code_text(rc);
        for (const char* name : names) {
            snap.readers.push_back(PcscReader{name, PcscCardState::Offline});
        }
        return snap;
    }

    snap.detail = "up";
    for (size_t i = 0; i < names.size(); ++i) {
        snap.readers.push_back(PcscReader{names[i], card_state(states[i].dwEventState)});
    }
    return snap;
#else
    snap.availability = PcscAvailability::Unsupported;
    snap.detail = "unavailable";
    return snap;
#endif
}

} // namespace platform
