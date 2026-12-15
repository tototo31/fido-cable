#include "hidraw_enumerator.h"

#include <cctype>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace fido {
namespace {

namespace fs = std::filesystem;

bool parse_report_descriptor_for_fido(const std::vector<uint8_t>& rd) {
    uint16_t usage_page = 0;
    uint16_t usage = 0;
    size_t pos = 0;
    while (pos < rd.size()) {
        const uint8_t key = rd[pos];
        size_t key_size = 1;
        size_t data_size = 0;
        if (key == 0xFE) {
            if (pos + 2 >= rd.size()) {
                break;
            }
            data_size = rd[pos + 1];
            key_size = 3;
        } else {
            data_size = key & 0x03;
            if (data_size == 3) {
                data_size = 4;
            }
        }
        if (pos + key_size + data_size > rd.size()) {
            break;
        }

        const uint8_t tag = key & 0xFC;
        auto read_u16 = [&](size_t offset) -> uint16_t {
            if (data_size == 1) {
                return rd[offset];
            }
            if (data_size >= 2) {
                return static_cast<uint16_t>(rd[offset] | (rd[offset + 1] << 8));
            }
            return 0;
        };

        if (tag == 0x04) {
            usage_page = read_u16(pos + key_size);
        } else if (tag == 0x08) {
            usage = read_u16(pos + key_size);
        }

        if (usage_page == kFidoUsagePage && usage == kFidoUsage) {
            return true;
        }
        pos += key_size + data_size;
    }
    return usage_page == kFidoUsagePage;
}

uint16_t read_hex_id(const fs::path& path) {
    std::ifstream in(path);
    if (!in) {
        return 0;
    }
    std::string text;
    in >> text;
    try {
        return static_cast<uint16_t>(std::stoul(text, nullptr, 16));
    } catch (...) {
        return 0;
    }
}

std::string read_trimmed(const fs::path& path) {
    std::ifstream in(path);
    if (!in) {
        return {};
    }
    std::ostringstream oss;
    oss << in.rdbuf();
    std::string value = oss.str();
    while (!value.empty() && (value.back() == '\n' || value.back() == '\r' || value.back() == ' ')) {
        value.pop_back();
    }
    while (!value.empty() && value.front() == ' ') {
        value.erase(value.begin());
    }
    return value;
}

std::string uevent_field(const fs::path& uevent_path, const char* key) {
    std::ifstream in(uevent_path);
    if (!in) {
        return {};
    }
    const std::string prefix = std::string(key) + "=";
    std::string line;
    while (std::getline(in, line)) {
        if (line.rfind(prefix, 0) != 0) {
            continue;
        }
        std::string value = line.substr(prefix.size());
        while (!value.empty() && (value.back() == '\n' || value.back() == '\r' || value.back() == ' ')) {
            value.pop_back();
        }
        return value;
    }
    return {};
}

HidDeviceInfo device_from_hidraw(const fs::path& hidraw_sys) {
    HidDeviceInfo info;
    info.path = "/dev/" + hidraw_sys.filename().string();

    const fs::path hid_link = hidraw_sys / "device";
    const fs::path report_path = hid_link / "report_descriptor";
    std::ifstream report_in(report_path, std::ios::binary);
    if (!report_in) {
        return {};
    }
    std::vector<uint8_t> rd((std::istreambuf_iterator<char>(report_in)),
                            std::istreambuf_iterator<char>());
    if (!parse_report_descriptor_for_fido(rd)) {
        return {};
    }

    // Resolve the hidraw "device" symlink so parent walks reach the USB node.
    // Walking /sys/class/hidraw/hidrawN/device/.. stays under hidraw/ otherwise.
    std::error_code ec;
    fs::path hid_dev = fs::weakly_canonical(hid_link, ec);
    if (ec || hid_dev.empty()) {
        hid_dev = hid_link;
    }

    const std::string hid_name = uevent_field(hid_dev / "uevent", "HID_NAME");
    const std::string hid_uniq = uevent_field(hid_dev / "uevent", "HID_UNIQ");

    fs::path node = hid_dev;
    for (int i = 0; i < 10; ++i) {
        if (fs::exists(node / "idVendor", ec)) {
            info.vendor_id = read_hex_id(node / "idVendor");
            info.product_id = read_hex_id(node / "idProduct");
            info.manufacturer = read_trimmed(node / "manufacturer");
            info.product = read_trimmed(node / "product");
            info.serial = read_trimmed(node / "serial");
            break;
        }
        const fs::path parent = node.parent_path();
        if (parent.empty() || parent == node) {
            break;
        }
        node = parent;
    }

    if (info.product.empty() && !hid_name.empty()) {
        info.product = hid_name;
    }
    if (info.serial.empty() && !hid_uniq.empty()) {
        info.serial = hid_uniq;
    }
    if (info.manufacturer.empty() && !hid_name.empty()) {
        const auto space = hid_name.find(' ');
        if (space != std::string::npos && space > 0) {
            info.manufacturer = hid_name.substr(0, space);
        }
    }
    if (info.product.empty()) {
        info.product = "FIDO Key";
    }
    info.virtual_bridge = info.product == "pcsc-fido virtual NFC bridge";
    return info;
}

HidDeviceInfo make_mock_device() {
    HidDeviceInfo info;
    info.path = "mock:fido0";
    info.vendor_id = 0x1050;
    info.product_id = 0x0407;
    info.manufacturer = "Mock";
    info.product = "Desktop Mock Key";
    info.mock = true;
    return info;
}

} // namespace

std::vector<HidDeviceInfo> enumerate_fido_hidraw_devices(bool include_mock_when_empty) {
    std::vector<HidDeviceInfo> devices;
    const fs::path root{"/sys/class/hidraw"};
    std::error_code ec;
    if (fs::exists(root, ec)) {
        for (const auto& entry : fs::directory_iterator(root, ec)) {
            if (ec || !entry.is_directory()) {
                continue;
            }
            auto info = device_from_hidraw(entry.path());
            if (!info.path.empty()) {
                devices.push_back(std::move(info));
            }
        }
    }

    if (devices.empty() && include_mock_when_empty) {
        devices.push_back(make_mock_device());
    }
    return devices;
}

} // namespace fido
