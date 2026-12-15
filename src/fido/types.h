#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace fido {

constexpr uint16_t kFidoUsagePage = 0xF1D0;
constexpr uint16_t kFidoUsage = 0x01;
constexpr size_t kHidReportSize = 64;
constexpr uint32_t kBroadcastCid = 0xFFFFFFFFu;

// CTAPHID command codes (without TYPE_INIT). Wire init packets OR with kCtapHidTypeInit.
constexpr uint8_t kCtapHidTypeInit = 0x80;
constexpr uint8_t kCtapHidCmdPing = 0x01;
constexpr uint8_t kCtapHidCmdInit = 0x06;
constexpr uint8_t kCtapHidCmdWink = 0x08;
constexpr uint8_t kCtapHidCmdCbor = 0x10;
constexpr uint8_t kCtapHidCmdCancel = 0x11;
constexpr uint8_t kCtapHidCmdKeepalive = 0x3B;
constexpr uint8_t kCtapHidCmdError = 0x3F;

struct HidDeviceInfo {
    std::string path;
    uint16_t vendor_id{0};
    uint16_t product_id{0};
    std::string manufacturer;
    std::string product;
    std::string serial;
    bool mock{false};
    // pcsc-fido's UHID device. The keys list shows the PC/SC reader and card instead of its HID name.
    bool virtual_bridge{false};
};

struct GetInfoResult {
    std::vector<std::string> versions;
    std::vector<std::string> extensions;
    std::array<uint8_t, 16> aaguid{};
    bool has_aaguid{false};
    std::vector<std::string> option_flags;
    std::string summary;
};

enum class QrFlowHint {
    GetAssertion,
    MakeCredential,
    Other,
};

struct QrPayload {
    std::array<uint8_t, 33> peer_public_key{};
    std::array<uint8_t, 16> qr_secret{};
    int tunnel_domains{0};
    int64_t timestamp{0};
    bool supports_linking{false};
    QrFlowHint flow{QrFlowHint::Other};
    std::string raw_uri;
    std::string flow_label;
};

enum class CableState {
    Idle,
    WaitingForPhone,
    Advertising,
    TunnelConnected,
    Proxying,
    Completed,
    Failed,
};

inline const char* cable_state_label(CableState state) {
    switch (state) {
    case CableState::Idle:
        return "Idle";
    case CableState::WaitingForPhone:
        return "Waiting";
    case CableState::Advertising:
        return "Advertising";
    case CableState::TunnelConnected:
        return "Connected";
    case CableState::Proxying:
        return "Proxying";
    case CableState::Completed:
        return "Done";
    case CableState::Failed:
        return "Failed";
    }
    return "Unknown";
}

inline const char* flow_hint_label(QrFlowHint hint) {
    switch (hint) {
    case QrFlowHint::GetAssertion:
        return "Sign in";
    case QrFlowHint::MakeCredential:
        return "Register";
    case QrFlowHint::Other:
        return "Passkey";
    }
    return "Passkey";
}

} // namespace fido
