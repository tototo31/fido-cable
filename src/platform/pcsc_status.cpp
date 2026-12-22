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

bool card_missing(pcsc_long code) {
    return code == PCSC_E_NO_SMARTCARD || code == PCSC_W_REMOVED_CARD;
}

bool card_mute(pcsc_long code) {
    return code == PCSC_W_UNRESPONSIVE_CARD || code == PCSC_W_UNPOWERED_CARD;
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
#endif
}

PcscMonitor::~PcscMonitor() {
    shutdown();
}

void PcscMonitor::start() {
#if !USE_DESKTOP && defined(HAVE_PCSCLITE) && HAVE_PCSCLITE
    std::lock_guard<std::mutex> lock(mutex_);
    if (stop_ || thread_.joinable()) {
        return;
    }
    thread_ = std::thread([this] { thread_main(); });
#else
    return;
#endif
}

void PcscMonitor::shutdown() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stop_ = true;
        snapshot_handler_ = nullptr;
        snapshot_user_ = nullptr;
        interrogate_handler_ = nullptr;
        interrogate_user_ = nullptr;
    }
    cv_.notify_all();
    if (thread_.joinable()) {
        thread_.join();
    }
}

void PcscMonitor::set_snapshot_handler(PcscSnapshotHandler handler, void* user) {
    std::lock_guard<std::mutex> lock(mutex_);
    snapshot_handler_ = handler;
    snapshot_user_ = user;
}

void PcscMonitor::set_interrogate_handler(PcscInterrogateHandler handler, void* user) {
    std::lock_guard<std::mutex> lock(mutex_);
    interrogate_handler_ = handler;
    interrogate_user_ = user;
}

void PcscMonitor::request_interrogate(const std::string& reader_name) {
#if USE_DESKTOP || !defined(HAVE_PCSCLITE) || !HAVE_PCSCLITE
    (void)reader_name;
    return;
#else
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (stop_) {
            return;
        }
        interrogate_requested_ = true;
        interrogate_reader_ = reader_name;
    }
    cv_.notify_all();
#endif
}

PcscSnapshot PcscMonitor::snapshot() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return latest_;
}

bool PcscMonitor::store_snapshot(PcscSnapshot snap) {
    PcscSnapshotHandler handler = nullptr;
    void* user = nullptr;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (stop_) {
            return false;
        }
        snap.generation = ++generation_;
        latest_ = std::move(snap);
        handler = snapshot_handler_;
        user = snapshot_user_;
    }
    if (handler) {
        handler(user);
    }
    return true;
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

        if (!store_snapshot(std::move(snap))) {
            break;
        }

        bool want_interrogate = false;
        std::string preferred_reader;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            cv_.wait_for(lock, std::chrono::seconds(1), [this] {
                return stop_ || interrogate_requested_;
            });
            if (stop_) {
                break;
            }
            want_interrogate = interrogate_requested_;
            interrogate_requested_ = false;
            if (want_interrogate) {
                preferred_reader = interrogate_reader_;
                interrogate_reader_.clear();
            }
        }
        if (!want_interrogate) {
            continue;
        }

        PcscInterrogation result = interrogate_present_card(preferred_reader);
        PcscInterrogateHandler handler = nullptr;
        void* user = nullptr;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (stop_) {
                break;
            }
            handler = interrogate_handler_;
            user = interrogate_user_;
        }
        if (handler) {
            handler(result, user);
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
        PcscReader reader{names[i], card_state(states[i].dwEventState), {}};
        const pcsc_dword atr_len = states[i].cbAtr;
        if (atr_len > 0 && atr_len <= static_cast<pcsc_dword>(PCSC_MAX_ATR_SIZE)) {
            reader.atr.assign(states[i].rgbAtr, states[i].rgbAtr + atr_len);
        }
        snap.readers.push_back(std::move(reader));
    }
    return snap;
#else
    snap.availability = PcscAvailability::Unsupported;
    snap.detail = "unavailable";
    return snap;
#endif
}

PcscInterrogation PcscMonitor::interrogate_present_card(const std::string& preferred_reader) {
    PcscInterrogation out;
#if !USE_DESKTOP && defined(HAVE_PCSCLITE) && HAVE_PCSCLITE
    const PcscSnapshot snap = query_once();
    if (!store_snapshot(snap)) {
        out.status = PcscInterrogation::Status::Error;
        out.detail = "stopped";
        return out;
    }
    if (snap.availability != PcscAvailability::Ready) {
        out.status = PcscInterrogation::Status::Error;
        out.detail = snap.detail.empty() ? "not ready" : snap.detail;
        return out;
    }
    if (snap.readers.empty()) {
        out.status = PcscInterrogation::Status::NoCard;
        out.detail = "no readers";
        return out;
    }

    const PcscReader* chosen = nullptr;
    bool mute = false;
    if (!preferred_reader.empty()) {
        for (const PcscReader& reader : snap.readers) {
            if (reader.name != preferred_reader) {
                continue;
            }
            if (reader.state == PcscCardState::Present) {
                chosen = &reader;
                break;
            }
            if (reader.state == PcscCardState::Mute) {
                mute = true;
            }
        }
    }
    if (!chosen && !mute) {
        for (const PcscReader& reader : snap.readers) {
            if (reader.state == PcscCardState::Present) {
                chosen = &reader;
                break;
            }
            if (reader.state == PcscCardState::Mute) {
                mute = true;
            }
        }
    }
    if (!chosen) {
        out.status = PcscInterrogation::Status::NoCard;
        out.detail = mute ? "card mute" : "no card";
        return out;
    }
    out.reader = chosen->name;

    if (!pcsc_context_open_) {
        out.status = PcscInterrogation::Status::Error;
        out.detail = "no context";
        return out;
    }

    pcsc_handle card = 0;
    pcsc_dword protocol = 0;
    const pcsc_long connect_rc = SCardConnect(static_cast<pcsc_context>(pcsc_context_),
                                              chosen->name.c_str(),
                                              PCSC_SHARE_SHARED,
                                              PCSC_PROTOCOL_T0 | PCSC_PROTOCOL_T1,
                                              &card,
                                              &protocol);
    if (daemon_down(connect_rc)) {
        release_context();
        out.status = PcscInterrogation::Status::Error;
        out.detail = "no service";
        return out;
    }
    if (card_missing(connect_rc)) {
        out.status = PcscInterrogation::Status::NoCard;
        out.detail = "no card";
        return out;
    }
    if (card_mute(connect_rc)) {
        out.status = PcscInterrogation::Status::NoCard;
        out.detail = "card mute";
        return out;
    }
    if (connect_rc == PCSC_E_SHARING_VIOLATION) {
        out.status = PcscInterrogation::Status::Busy;
        out.detail = "busy";
        return out;
    }
    if (connect_rc != PCSC_S_SUCCESS || card == 0) {
        out.status = PcscInterrogation::Status::Error;
        out.detail = connect_rc == PCSC_E_PROTO_MISMATCH ? "no T=0/T=1" : code_text(connect_rc);
        return out;
    }

    unsigned char atr[PCSC_MAX_ATR_SIZE] = {};
    pcsc_dword atr_len = PCSC_MAX_ATR_SIZE;
    char reader_name[256] = {};
    pcsc_dword reader_len = sizeof(reader_name);
    pcsc_dword state = 0;
    pcsc_dword active_protocol = 0;
    const pcsc_long status_rc = SCardStatus(card,
                                            reader_name,
                                            &reader_len,
                                            &state,
                                            &active_protocol,
                                            atr,
                                            &atr_len);
    (void)state;
    SCardDisconnect(card, PCSC_LEAVE_CARD);
    if (status_rc != PCSC_S_SUCCESS) {
        out.status = PcscInterrogation::Status::Error;
        out.detail = code_text(status_rc);
        out.protocol = static_cast<int>(protocol);
        return out;
    }

    if (atr_len > PCSC_MAX_ATR_SIZE) {
        atr_len = PCSC_MAX_ATR_SIZE;
    }
    out.status = PcscInterrogation::Status::Ok;
    out.protocol = static_cast<int>(active_protocol != 0 ? active_protocol : protocol);
    out.atr.assign(atr, atr + atr_len);
    return out;
#else
    (void)preferred_reader;
    out.status = PcscInterrogation::Status::Unsupported;
    out.detail = "unavailable";
    return out;
#endif
}

} // namespace platform
