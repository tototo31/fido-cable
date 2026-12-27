#include "ctap_pcsc.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <thread>

#if !USE_DESKTOP && defined(HAVE_PCSCLITE) && HAVE_PCSCLITE
#include "pcsclite_abi.h"
#endif

namespace fido {
namespace {

constexpr uint8_t kFidoAid[] = {0xA0, 0x00, 0x00, 0x06, 0x47, 0x2F, 0x00, 0x01};
constexpr size_t kShortApduChunk = 250;
constexpr uint16_t kSwSuccess = 0x9000;
constexpr uint16_t kSwUpdate = 0x9100;
constexpr uint8_t kSw1MoreData = 0x61;
constexpr auto kCborTimeout = std::chrono::seconds(30);
constexpr auto kGetResponsePoll = std::chrono::milliseconds(100);
constexpr size_t kMaxResponseBytes = 65536;

} // namespace

bool is_pcsc_path(const std::string& path) {
    const size_t prefix_len = std::strlen(kPcscPathPrefix);
    return path.size() >= prefix_len && path.compare(0, prefix_len, kPcscPathPrefix) == 0;
}

std::string pcsc_reader_from_path(const std::string& path) {
    if (!is_pcsc_path(path)) {
        return {};
    }
    return path.substr(std::strlen(kPcscPathPrefix));
}

std::string pcsc_path_for_reader(const std::string& reader) {
    return std::string(kPcscPathPrefix) + reader;
}

CtapPcscDevice::~CtapPcscDevice() {
    close();
}

const std::string& CtapPcscDevice::reader() const {
    return reader_;
}

#if USE_DESKTOP || !defined(HAVE_PCSCLITE) || !HAVE_PCSCLITE

bool CtapPcscDevice::open(const std::string& reader, std::string& error) {
    (void)reader;
    close();
    error = "PC/SC unavailable";
    return false;
}

void CtapPcscDevice::close() {
    reader_.clear();
    context_ = 0;
    card_ = 0;
    protocol_ = 0;
    context_open_ = false;
    card_open_ = false;
}

bool CtapPcscDevice::is_open() const {
    return false;
}

bool CtapPcscDevice::cbor(const std::vector<uint8_t>& request,
                          std::vector<uint8_t>& response,
                          std::string& error) {
    (void)request;
    response.clear();
    error = "PC/SC unavailable";
    return false;
}

bool CtapPcscDevice::transmit(const uint8_t* send,
                              size_t send_len,
                              std::vector<uint8_t>& recv,
                              std::string& error) {
    (void)send;
    (void)send_len;
    recv.clear();
    error = "PC/SC unavailable";
    return false;
}

bool CtapPcscDevice::exchange_apdu(uint8_t cla,
                                   uint8_t ins,
                                   uint8_t p1,
                                   uint8_t p2,
                                   const uint8_t* data,
                                   size_t data_len,
                                   bool with_le,
                                   std::vector<uint8_t>& response,
                                   uint16_t& sw,
                                   std::string& error) {
    (void)cla;
    (void)ins;
    (void)p1;
    (void)p2;
    (void)data;
    (void)data_len;
    (void)with_le;
    response.clear();
    sw = 0;
    error = "PC/SC unavailable";
    return false;
}

bool CtapPcscDevice::select_fido(std::string& error) {
    error = "PC/SC unavailable";
    return false;
}

bool pcsc_card_is_fido(const std::string& reader, std::string& error) {
    (void)reader;
    error = "PC/SC unavailable";
    return false;
}

#else

namespace {

std::string pcsc_error_text(pcsc_long code) {
    if (code == PCSC_E_NO_SERVICE || code == PCSC_E_SERVICE_STOPPED) {
        return "PC/SC daemon down";
    }
    if (code == PCSC_E_NO_SMARTCARD || code == PCSC_W_REMOVED_CARD) {
        return "no card";
    }
    if (code == PCSC_W_UNRESPONSIVE_CARD || code == PCSC_W_UNPOWERED_CARD) {
        return "card mute";
    }
    if (code == PCSC_E_SHARING_VIOLATION) {
        return "busy";
    }
    if (code == PCSC_E_PROTO_MISMATCH) {
        return "no T=0/T=1";
    }
    if (code == PCSC_E_NO_READERS_AVAILABLE) {
        return "no readers";
    }
    char buf[48];
    std::snprintf(buf, sizeof(buf), "PC/SC error 0x%08lx", static_cast<unsigned long>(code));
    return buf;
}

std::string sw_error_text(uint16_t sw) {
    char buf[40];
    std::snprintf(buf, sizeof(buf), "APDU failed SW=%04X", sw);
    return buf;
}

} // namespace

bool CtapPcscDevice::open(const std::string& reader, std::string& error) {
    close();
    if (reader.empty()) {
        error = "empty PC/SC reader";
        return false;
    }

    pcsc_context context = 0;
    pcsc_long rc = SCardEstablishContext(PCSC_SCOPE_SYSTEM, nullptr, nullptr, &context);
    if (rc != PCSC_S_SUCCESS) {
        error = pcsc_error_text(rc);
        return false;
    }
    context_ = static_cast<long>(context);
    context_open_ = true;
    reader_ = reader;

    pcsc_handle card = 0;
    pcsc_dword protocol = 0;
    rc = SCardConnect(static_cast<pcsc_context>(context_),
                      reader_.c_str(),
                      PCSC_SHARE_SHARED,
                      PCSC_PROTOCOL_T0 | PCSC_PROTOCOL_T1,
                      &card,
                      &protocol);
    if (rc != PCSC_S_SUCCESS || card == 0) {
        error = pcsc_error_text(rc);
        close();
        return false;
    }
    card_ = static_cast<long>(card);
    protocol_ = protocol;
    card_open_ = true;

    if (!select_fido(error)) {
        close();
        return false;
    }
    return true;
}

void CtapPcscDevice::close() {
    if (card_open_) {
        SCardDisconnect(static_cast<pcsc_handle>(card_), PCSC_LEAVE_CARD);
    }
    if (context_open_) {
        SCardReleaseContext(static_cast<pcsc_context>(context_));
    }
    reader_.clear();
    context_ = 0;
    card_ = 0;
    protocol_ = 0;
    context_open_ = false;
    card_open_ = false;
}

bool CtapPcscDevice::is_open() const {
    return card_open_;
}

bool CtapPcscDevice::transmit(const uint8_t* send,
                              size_t send_len,
                              std::vector<uint8_t>& recv,
                              std::string& error) {
    recv.clear();
    if (!card_open_) {
        error = "device not open";
        return false;
    }

    pcsc_io_request send_pci{};
    send_pci.dwProtocol = static_cast<pcsc_dword>(protocol_);
    send_pci.cbPciLength = sizeof(send_pci);
    pcsc_io_request recv_pci{};

    std::vector<unsigned char> buffer(4096);
    pcsc_dword recv_len = static_cast<pcsc_dword>(buffer.size());
    pcsc_long rc = SCardTransmit(static_cast<pcsc_handle>(card_),
                                 &send_pci,
                                 send,
                                 static_cast<pcsc_dword>(send_len),
                                 &recv_pci,
                                 buffer.data(),
                                 &recv_len);
    if (rc == PCSC_E_INSUFFICIENT_BUFFER && recv_len > 0 && recv_len <= kMaxResponseBytes) {
        buffer.assign(static_cast<size_t>(recv_len), 0);
        recv_len = static_cast<pcsc_dword>(buffer.size());
        rc = SCardTransmit(static_cast<pcsc_handle>(card_),
                           &send_pci,
                           send,
                           static_cast<pcsc_dword>(send_len),
                           &recv_pci,
                           buffer.data(),
                           &recv_len);
    }
    if (rc != PCSC_S_SUCCESS) {
        error = pcsc_error_text(rc);
        return false;
    }
    if (recv_len < 2) {
        error = "short APDU response";
        return false;
    }
    recv.assign(buffer.begin(), buffer.begin() + static_cast<size_t>(recv_len));
    return true;
}

bool CtapPcscDevice::exchange_apdu(uint8_t cla,
                                   uint8_t ins,
                                   uint8_t p1,
                                   uint8_t p2,
                                   const uint8_t* data,
                                   size_t data_len,
                                   bool with_le,
                                   std::vector<uint8_t>& response,
                                   uint16_t& sw,
                                   std::string& error) {
    response.clear();
    sw = 0;
    if (data_len > 0 && data == nullptr) {
        error = "invalid APDU data";
        return false;
    }

    size_t offset = 0;
    while (data_len - offset > kShortApduChunk) {
        std::vector<uint8_t> apdu;
        apdu.reserve(5 + kShortApduChunk);
        apdu.push_back(static_cast<uint8_t>(cla | 0x10));
        apdu.push_back(ins);
        apdu.push_back(p1);
        apdu.push_back(p2);
        apdu.push_back(static_cast<uint8_t>(kShortApduChunk));
        apdu.insert(apdu.end(), data + offset, data + offset + kShortApduChunk);

        std::vector<uint8_t> chunk_response;
        if (!transmit(apdu.data(), apdu.size(), chunk_response, error)) {
            return false;
        }
        const uint16_t chunk_sw = static_cast<uint16_t>(
            (static_cast<uint16_t>(chunk_response[chunk_response.size() - 2]) << 8) |
            chunk_response[chunk_response.size() - 1]);
        if (chunk_sw != kSwSuccess) {
            error = sw_error_text(chunk_sw);
            return false;
        }
        offset += kShortApduChunk;
    }

    std::vector<uint8_t> apdu;
    const size_t last_len = data_len - offset;
    apdu.reserve(6 + last_len);
    apdu.push_back(cla);
    apdu.push_back(ins);
    apdu.push_back(p1);
    apdu.push_back(p2);
    if (last_len > 0) {
        apdu.push_back(static_cast<uint8_t>(last_len));
        apdu.insert(apdu.end(), data + offset, data + data_len);
    }
    if (with_le) {
        apdu.push_back(0x00);
    }

    std::vector<uint8_t> raw;
    if (!transmit(apdu.data(), apdu.size(), raw, error)) {
        return false;
    }

    while (true) {
        sw = static_cast<uint16_t>((static_cast<uint16_t>(raw[raw.size() - 2]) << 8) |
                                   raw[raw.size() - 1]);
        response.insert(response.end(), raw.begin(), raw.end() - 2);
        if (response.size() > kMaxResponseBytes) {
            error = "APDU response too large";
            return false;
        }
        if ((sw >> 8) != kSw1MoreData) {
            return true;
        }

        const uint8_t le = static_cast<uint8_t>(sw & 0xFF);
        const uint8_t get_response[] = {0x00, 0xC0, 0x00, 0x00, le};
        if (!transmit(get_response, sizeof(get_response), raw, error)) {
            return false;
        }
    }
}

bool CtapPcscDevice::select_fido(std::string& error) {
    std::vector<uint8_t> response;
    uint16_t sw = 0;
    if (!exchange_apdu(0x00, 0xA4, 0x04, 0x00, kFidoAid, sizeof(kFidoAid), false, response, sw, error)) {
        return false;
    }
    if (sw != kSwSuccess && ((sw >> 8) == 0x6C || sw == 0x6700)) {
        if (!exchange_apdu(0x00, 0xA4, 0x04, 0x00, kFidoAid, sizeof(kFidoAid), true, response, sw, error)) {
            return false;
        }
    }
    if (sw != kSwSuccess) {
        error = sw == 0x6A82 ? "FIDO applet not found" : sw_error_text(sw);
        return false;
    }
    return true;
}

bool CtapPcscDevice::cbor(const std::vector<uint8_t>& request,
                          std::vector<uint8_t>& response,
                          std::string& error) {
    response.clear();
    if (!is_open()) {
        error = "device not open";
        return false;
    }
    if (request.empty()) {
        error = "empty CTAP request";
        return false;
    }

    const auto deadline = std::chrono::steady_clock::now() + kCborTimeout;
    std::vector<uint8_t> apdu_response;
    uint16_t sw = 0;
    if (!exchange_apdu(0x80,
                       0x10,
                       0x80,
                       0x00,
                       request.data(),
                       request.size(),
                       true,
                       apdu_response,
                       sw,
                       error)) {
        return false;
    }

    bool waited = false;
    while (sw == kSwUpdate) {
        if (std::chrono::steady_clock::now() >= deadline) {
            error = "CTAP NFC receive timeout";
            return false;
        }
        if (waited) {
            std::this_thread::sleep_for(kGetResponsePoll);
        }
        waited = true;
        if (!exchange_apdu(0x80, 0x11, 0x00, 0x00, nullptr, 0, true, apdu_response, sw, error)) {
            return false;
        }
    }

    if (sw != kSwSuccess) {
        error = sw_error_text(sw);
        return false;
    }
    if (apdu_response.empty()) {
        error = "empty CTAP response";
        return false;
    }
    response = std::move(apdu_response);
    return true;
}

bool pcsc_card_is_fido(const std::string& reader, std::string& error) {
    CtapPcscDevice device;
    return device.open(reader, error);
}

#endif

} // namespace fido
