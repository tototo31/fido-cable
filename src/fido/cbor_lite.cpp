#include "cbor_lite.h"

namespace fido::cbor {
namespace {

bool read_additional(const uint8_t* data,
                     size_t size,
                     size_t& pos,
                     uint8_t additional,
                     uint64_t& out) {
    if (additional < 24) {
        out = additional;
        return true;
    }
    size_t len = 0;
    switch (additional) {
    case 24:
        len = 1;
        break;
    case 25:
        len = 2;
        break;
    case 26:
        len = 4;
        break;
    case 27:
        len = 8;
        break;
    default:
        return false;
    }
    if (pos + len > size) {
        return false;
    }
    out = 0;
    for (size_t i = 0; i < len; ++i) {
        out = (out << 8) | data[pos++];
    }
    return true;
}

std::optional<Value> decode_at(const uint8_t* data, size_t size, size_t& pos) {
    if (pos >= size) {
        return std::nullopt;
    }
    const uint8_t initial = data[pos++];
    Value value;
    value.major = static_cast<Major>(initial >> 5);
    uint64_t additional_value = 0;
    if (!read_additional(data, size, pos, initial & 0x1F, additional_value)) {
        return std::nullopt;
    }

    switch (value.major) {
    case Major::Unsigned:
        value.integer = additional_value;
        return value;
    case Major::Negative:
        value.integer = additional_value;
        return value;
    case Major::Bytes: {
        if (pos + additional_value > size) {
            return std::nullopt;
        }
        value.bytes.assign(data + pos, data + pos + additional_value);
        pos += static_cast<size_t>(additional_value);
        return value;
    }
    case Major::Text: {
        if (pos + additional_value > size) {
            return std::nullopt;
        }
        value.text.assign(reinterpret_cast<const char*>(data + pos),
                          static_cast<size_t>(additional_value));
        pos += static_cast<size_t>(additional_value);
        return value;
    }
    case Major::Array: {
        value.array.reserve(static_cast<size_t>(additional_value));
        for (uint64_t i = 0; i < additional_value; ++i) {
            auto item = decode_at(data, size, pos);
            if (!item) {
                return std::nullopt;
            }
            value.array.push_back(std::move(*item));
        }
        return value;
    }
    case Major::Map: {
        value.map.reserve(static_cast<size_t>(additional_value));
        for (uint64_t i = 0; i < additional_value; ++i) {
            auto key = decode_at(data, size, pos);
            auto val = decode_at(data, size, pos);
            if (!key || !val) {
                return std::nullopt;
            }
            value.map.emplace_back(std::move(*key), std::move(*val));
        }
        return value;
    }
    case Major::Tag: {
        auto tagged = decode_at(data, size, pos);
        if (!tagged) {
            return std::nullopt;
        }
        return tagged;
    }
    case Major::Simple:
        value.integer = additional_value;
        return value;
    }
    return std::nullopt;
}

void append_header(std::vector<uint8_t>& out, Major major, uint64_t value) {
    const uint8_t hi = static_cast<uint8_t>(static_cast<uint8_t>(major) << 5);
    if (value < 24) {
        out.push_back(static_cast<uint8_t>(hi | value));
    } else if (value <= 0xFF) {
        out.push_back(static_cast<uint8_t>(hi | 24));
        out.push_back(static_cast<uint8_t>(value));
    } else if (value <= 0xFFFF) {
        out.push_back(static_cast<uint8_t>(hi | 25));
        out.push_back(static_cast<uint8_t>((value >> 8) & 0xFF));
        out.push_back(static_cast<uint8_t>(value & 0xFF));
    } else if (value <= 0xFFFFFFFFULL) {
        out.push_back(static_cast<uint8_t>(hi | 26));
        for (int shift = 24; shift >= 0; shift -= 8) {
            out.push_back(static_cast<uint8_t>((value >> shift) & 0xFF));
        }
    } else {
        out.push_back(static_cast<uint8_t>(hi | 27));
        for (int shift = 56; shift >= 0; shift -= 8) {
            out.push_back(static_cast<uint8_t>((value >> shift) & 0xFF));
        }
    }
}

} // namespace

std::optional<Value> decode(const uint8_t* data, size_t size, size_t* consumed) {
    size_t pos = 0;
    auto value = decode_at(data, size, pos);
    if (value && consumed) {
        *consumed = pos;
    }
    return value;
}

std::vector<uint8_t> encode_unsigned(uint64_t value) {
    std::vector<uint8_t> out;
    append_header(out, Major::Unsigned, value);
    return out;
}

std::vector<uint8_t> encode_bytes(const uint8_t* data, size_t size) {
    std::vector<uint8_t> out;
    append_header(out, Major::Bytes, size);
    out.insert(out.end(), data, data + size);
    return out;
}

std::vector<uint8_t> encode_text(const std::string& text) {
    std::vector<uint8_t> out;
    append_header(out, Major::Text, text.size());
    out.insert(out.end(), text.begin(), text.end());
    return out;
}

std::vector<uint8_t> encode_array_header(size_t count) {
    std::vector<uint8_t> out;
    append_header(out, Major::Array, count);
    return out;
}

std::vector<uint8_t> encode_map_header(size_t count) {
    std::vector<uint8_t> out;
    append_header(out, Major::Map, count);
    return out;
}

const Value* map_get(const Value& map, int64_t key) {
    if (map.major != Major::Map) {
        return nullptr;
    }
    for (const auto& entry : map.map) {
        if (entry.first.major == Major::Unsigned &&
            static_cast<int64_t>(entry.first.integer) == key) {
            return &entry.second;
        }
        if (entry.first.major == Major::Negative &&
            static_cast<int64_t>(-1 - static_cast<int64_t>(entry.first.integer)) == key) {
            return &entry.second;
        }
    }
    return nullptr;
}

std::string value_as_text(const Value& value) {
    if (value.major == Major::Text) {
        return value.text;
    }
    return {};
}

std::vector<uint8_t> value_as_bytes(const Value& value) {
    if (value.major == Major::Bytes) {
        return value.bytes;
    }
    return {};
}

} // namespace fido::cbor
