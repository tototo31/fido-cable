#include "qr_parser.h"

#include "cbor_lite.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <optional>

namespace fido {
namespace {

bool starts_with_insensitive(const std::string& text, const std::string& prefix) {
    if (text.size() < prefix.size()) {
        return false;
    }
    for (size_t i = 0; i < prefix.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(text[i])) !=
            std::tolower(static_cast<unsigned char>(prefix[i]))) {
            return false;
        }
    }
    return true;
}

std::optional<std::vector<uint8_t>> digits_to_bytes(const std::string& digits) {
    if (digits.empty() || !std::all_of(digits.begin(), digits.end(), [](char c) {
            return c >= '0' && c <= '9';
        })) {
        return std::nullopt;
    }

    // Remainder lengths 1..6 bytes use 3,5,8,10,13,15 digits.
    static constexpr int kPartialDigits[] = {0, 3, 5, 8, 10, 13, 15};
    std::vector<uint8_t> out;
    size_t pos = 0;
    while (pos + 17 <= digits.size()) {
        const std::string chunk = digits.substr(pos, 17);
        pos += 17;
        unsigned long long value = 0;
        try {
            value = std::stoull(chunk);
        } catch (...) {
            return std::nullopt;
        }
        for (int i = 0; i < 7; ++i) {
            out.push_back(static_cast<uint8_t>((value >> (8 * i)) & 0xFF));
        }
    }

    const size_t remaining = digits.size() - pos;
    if (remaining == 0) {
        return out;
    }

    int byte_len = -1;
    for (int len = 1; len <= 6; ++len) {
        if (static_cast<size_t>(kPartialDigits[len]) == remaining) {
            byte_len = len;
            break;
        }
    }
    if (byte_len < 0) {
        return std::nullopt;
    }

    unsigned long long value = 0;
    try {
        value = std::stoull(digits.substr(pos));
    } catch (...) {
        return std::nullopt;
    }
    for (int i = 0; i < byte_len; ++i) {
        out.push_back(static_cast<uint8_t>((value >> (8 * i)) & 0xFF));
    }
    return out;
}

std::string bytes_to_digits(const std::vector<uint8_t>& bytes) {
    static constexpr int kPartialDigits[] = {0, 3, 5, 8, 10, 13, 15};
    std::string out;
    size_t pos = 0;
    while (pos + 7 <= bytes.size()) {
        unsigned long long value = 0;
        for (int i = 0; i < 7; ++i) {
            value |= static_cast<unsigned long long>(bytes[pos + static_cast<size_t>(i)])
                     << (8 * i);
        }
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%017llu", value);
        out += buf;
        pos += 7;
    }
    const size_t rem = bytes.size() - pos;
    if (rem == 0) {
        return out;
    }
    unsigned long long value = 0;
    for (size_t i = 0; i < rem; ++i) {
        value |= static_cast<unsigned long long>(bytes[pos + i]) << (8 * i);
    }
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%0*llu", kPartialDigits[rem], value);
    out += buf;
    return out;
}

} // namespace

bool parse_fido_qr_uri(const std::string& uri, QrPayload& out, std::string& error) {
    out = {};
    out.raw_uri = uri;
    if (!starts_with_insensitive(uri, "FIDO:/")) {
        error = "not a FIDO:/ URI";
        return false;
    }
    const std::string digits = uri.substr(6);
    auto bytes = digits_to_bytes(digits);
    if (!bytes) {
        error = "invalid FIDO digit encoding";
        return false;
    }

    auto decoded = cbor::decode(bytes->data(), bytes->size());
    if (!decoded || decoded->major != cbor::Major::Map) {
        error = "invalid FIDO QR CBOR";
        return false;
    }

    const auto* key0 = cbor::map_get(*decoded, 0);
    const auto* key1 = cbor::map_get(*decoded, 1);
    if (!key0 || !key1) {
        error = "QR missing required keys";
        return false;
    }
    auto pubkey = cbor::value_as_bytes(*key0);
    auto secret = cbor::value_as_bytes(*key1);
    if (pubkey.size() != 33 || secret.size() != 16) {
        error = "QR key/secret size mismatch";
        return false;
    }
    std::copy(pubkey.begin(), pubkey.end(), out.peer_public_key.begin());
    std::copy(secret.begin(), secret.end(), out.qr_secret.begin());

    if (const auto* domains = cbor::map_get(*decoded, 2)) {
        if (domains->major == cbor::Major::Unsigned) {
            out.tunnel_domains = static_cast<int>(domains->integer);
        }
    }
    if (const auto* ts = cbor::map_get(*decoded, 3)) {
        if (ts->major == cbor::Major::Unsigned) {
            out.timestamp = static_cast<int64_t>(ts->integer);
        }
    }
    if (const auto* linking = cbor::map_get(*decoded, 4)) {
        out.supports_linking =
            linking->major == cbor::Major::Simple && linking->integer == 21; // true
    }
    if (const auto* flow = cbor::map_get(*decoded, 5)) {
        out.flow_label = cbor::value_as_text(*flow);
        if (out.flow_label == "ga") {
            out.flow = QrFlowHint::GetAssertion;
        } else if (out.flow_label == "mc") {
            out.flow = QrFlowHint::MakeCredential;
        } else {
            out.flow = QrFlowHint::Other;
            if (out.flow_label.empty()) {
                out.flow_label = "ga";
                out.flow = QrFlowHint::GetAssertion;
            }
        }
    } else {
        out.flow = QrFlowHint::GetAssertion;
        out.flow_label = "ga";
    }
    return true;
}

std::string sample_fido_qr_uri() {
    // Build a minimal valid FIDO QR CBOR map for desktop mock scanning.
    std::vector<uint8_t> map;
    auto hdr = cbor::encode_map_header(3);
    map.insert(map.end(), hdr.begin(), hdr.end());

    auto k0 = cbor::encode_unsigned(0);
    map.insert(map.end(), k0.begin(), k0.end());
    std::array<uint8_t, 33> pubkey{};
    pubkey[0] = 0x02;
    for (size_t i = 1; i < pubkey.size(); ++i) {
        pubkey[i] = static_cast<uint8_t>(i);
    }
    auto v0 = cbor::encode_bytes(pubkey.data(), pubkey.size());
    map.insert(map.end(), v0.begin(), v0.end());

    auto k1 = cbor::encode_unsigned(1);
    map.insert(map.end(), k1.begin(), k1.end());
    std::array<uint8_t, 16> secret{};
    for (size_t i = 0; i < secret.size(); ++i) {
        secret[i] = static_cast<uint8_t>(0x40 + i);
    }
    auto v1 = cbor::encode_bytes(secret.data(), secret.size());
    map.insert(map.end(), v1.begin(), v1.end());

    auto k5 = cbor::encode_unsigned(5);
    map.insert(map.end(), k5.begin(), k5.end());
    auto v5 = cbor::encode_text("ga");
    map.insert(map.end(), v5.begin(), v5.end());

    return "FIDO:/" + bytes_to_digits(map);
}

} // namespace fido
