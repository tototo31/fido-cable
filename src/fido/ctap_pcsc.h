#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace fido {

constexpr const char* kPcscPathPrefix = "pcsc:";

bool is_pcsc_path(const std::string& path);
std::string pcsc_reader_from_path(const std::string& path);
std::string pcsc_path_for_reader(const std::string& reader);

class CtapPcscDevice {
public:
    CtapPcscDevice() = default;
    ~CtapPcscDevice();
    CtapPcscDevice(const CtapPcscDevice&) = delete;
    CtapPcscDevice& operator=(const CtapPcscDevice&) = delete;

    bool open(const std::string& reader, std::string& error);
    void close();
    bool is_open() const;
    bool cbor(const std::vector<uint8_t>& request, std::vector<uint8_t>& response, std::string& error);
    const std::string& reader() const;

private:
    bool transmit(const uint8_t* send,
                  size_t send_len,
                  std::vector<uint8_t>& recv,
                  std::string& error);
    bool exchange_apdu(uint8_t cla,
                       uint8_t ins,
                       uint8_t p1,
                       uint8_t p2,
                       const uint8_t* data,
                       size_t data_len,
                       bool with_le,
                       std::vector<uint8_t>& response,
                       uint16_t& sw,
                       std::string& error);
    bool select_fido(std::string& error);

    std::string reader_;
    long context_{0};
    long card_{0};
    unsigned long protocol_{0};
    bool context_open_{false};
    bool card_open_{false};
};

// Connect, SELECT, disconnect. True if the FIDO applet answers.
// Desktop / no pcsclite: returns false and sets error to "PC/SC unavailable".
bool pcsc_card_is_fido(const std::string& reader, std::string& error);

} // namespace fido
