#pragma once

#include "ctap_hid.h"
#include "ctap_pcsc.h"
#include "ctap_st25r.h"
#include "types.h"

#include <string>
#include <vector>

namespace fido {

bool authenticator_get_info(CtapHidDevice& device, GetInfoResult& out, std::string& error);
bool authenticator_get_info(CtapPcscDevice& device, GetInfoResult& out, std::string& error);
bool authenticator_get_info(CtapSt25rDevice& device, GetInfoResult& out, std::string& error);

// Forward a raw CTAP2 CBOR command (starts with command byte) to the key and
// return the full response including status byte.
bool proxy_ctap2_cbor(CtapHidDevice& device,
                      const std::vector<uint8_t>& request,
                      std::vector<uint8_t>& response,
                      std::string& error);
bool proxy_ctap2_cbor(CtapPcscDevice& device,
                      const std::vector<uint8_t>& request,
                      std::vector<uint8_t>& response,
                      std::string& error);
bool proxy_ctap2_cbor(CtapSt25rDevice& device,
                      const std::vector<uint8_t>& request,
                      std::vector<uint8_t>& response,
                      std::string& error);

std::string format_aaguid(const std::array<uint8_t, 16>& aaguid);

} // namespace fido
