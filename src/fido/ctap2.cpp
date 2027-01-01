#include "ctap2.h"

#include "cbor_lite.h"

#include <cstdio>
#include <sstream>

namespace fido {
namespace {

constexpr uint8_t kCtapGetInfo = 0x04;

} // namespace

std::string format_aaguid(const std::array<uint8_t, 16>& aaguid) {
    char buf[40];
    std::snprintf(buf,
                  sizeof(buf),
                  "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x",
                  aaguid[0],
                  aaguid[1],
                  aaguid[2],
                  aaguid[3],
                  aaguid[4],
                  aaguid[5],
                  aaguid[6],
                  aaguid[7],
                  aaguid[8],
                  aaguid[9],
                  aaguid[10],
                  aaguid[11],
                  aaguid[12],
                  aaguid[13],
                  aaguid[14],
                  aaguid[15]);
    return buf;
}

bool proxy_ctap2_cbor(CtapHidDevice& device,
                      const std::vector<uint8_t>& request,
                      std::vector<uint8_t>& response,
                      std::string& error) {
    return device.exchange(kCtapHidCmdCbor, request, response, error);
}

bool proxy_ctap2_cbor(CtapPcscDevice& device,
                      const std::vector<uint8_t>& request,
                      std::vector<uint8_t>& response,
                      std::string& error) {
    return device.cbor(request, response, error);
}

bool proxy_ctap2_cbor(CtapSt25rDevice& device,
                      const std::vector<uint8_t>& request,
                      std::vector<uint8_t>& response,
                      std::string& error) {
    return device.cbor(request, response, error);
}

namespace {

bool parse_get_info_response(const std::vector<uint8_t>& response, GetInfoResult& out, std::string& error) {
    out = {};
    if (response.empty()) {
        error = "empty getInfo response";
        return false;
    }
    if (response[0] != 0x00) {
        error = ctap_status_text(response[0]);
        return false;
    }

    auto decoded = cbor::decode(response.data() + 1, response.size() - 1);
    if (!decoded || decoded->major != cbor::Major::Map) {
        error = "invalid getInfo CBOR";
        return false;
    }

    if (const auto* versions = cbor::map_get(*decoded, 1)) {
        if (versions->major == cbor::Major::Array) {
            for (const auto& item : versions->array) {
                auto text = cbor::value_as_text(item);
                if (!text.empty()) {
                    out.versions.push_back(std::move(text));
                }
            }
        }
    }
    if (const auto* extensions = cbor::map_get(*decoded, 2)) {
        if (extensions->major == cbor::Major::Array) {
            for (const auto& item : extensions->array) {
                auto text = cbor::value_as_text(item);
                if (!text.empty()) {
                    out.extensions.push_back(std::move(text));
                }
            }
        }
    }
    if (const auto* aaguid = cbor::map_get(*decoded, 3)) {
        auto bytes = cbor::value_as_bytes(*aaguid);
        if (bytes.size() == 16) {
            std::copy(bytes.begin(), bytes.end(), out.aaguid.begin());
            out.has_aaguid = true;
        }
    }
    if (const auto* options = cbor::map_get(*decoded, 4)) {
        if (options->major == cbor::Major::Map) {
            for (const auto& entry : options->map) {
                auto key = cbor::value_as_text(entry.first);
                if (key.empty()) {
                    continue;
                }
                const bool enabled =
                    entry.second.major == cbor::Major::Simple && entry.second.integer == 21; // true
                out.option_flags.push_back(key + (enabled ? "=1" : "=0"));
            }
        }
    }

    std::ostringstream summary;
    if (!out.versions.empty()) {
        summary << out.versions.front();
        for (size_t i = 1; i < out.versions.size(); ++i) {
            summary << "," << out.versions[i];
        }
    } else {
        summary << "CTAP2";
    }
    if (out.has_aaguid) {
        summary << "  " << format_aaguid(out.aaguid).substr(0, 8);
    }
    out.summary = summary.str();
    return true;
}

} // namespace

bool authenticator_get_info(CtapHidDevice& device, GetInfoResult& out, std::string& error) {
    out = {};
    std::vector<uint8_t> request{kCtapGetInfo};
    std::vector<uint8_t> response;
    if (!proxy_ctap2_cbor(device, request, response, error)) {
        return false;
    }
    return parse_get_info_response(response, out, error);
}

bool authenticator_get_info(CtapPcscDevice& device, GetInfoResult& out, std::string& error) {
    out = {};
    std::vector<uint8_t> request{kCtapGetInfo};
    std::vector<uint8_t> response;
    if (!proxy_ctap2_cbor(device, request, response, error)) {
        return false;
    }
    return parse_get_info_response(response, out, error);
}

bool authenticator_get_info(CtapSt25rDevice& device, GetInfoResult& out, std::string& error) {
    out = {};
    std::vector<uint8_t> request{kCtapGetInfo};
    std::vector<uint8_t> response;
    if (!proxy_ctap2_cbor(device, request, response, error)) {
        return false;
    }
    return parse_get_info_response(response, out, error);
}

} // namespace fido
