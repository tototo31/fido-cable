#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace fido::cbor {

enum class Major : uint8_t {
    Unsigned = 0,
    Negative = 1,
    Bytes = 2,
    Text = 3,
    Array = 4,
    Map = 5,
    Tag = 6,
    Simple = 7,
};

struct Value {
    Major major{Major::Simple};
    uint64_t integer{0};
    std::vector<uint8_t> bytes;
    std::string text;
    std::vector<Value> array;
    std::vector<std::pair<Value, Value>> map;
};

std::optional<Value> decode(const uint8_t* data, size_t size, size_t* consumed = nullptr);
std::vector<uint8_t> encode_unsigned(uint64_t value);
std::vector<uint8_t> encode_bytes(const uint8_t* data, size_t size);
std::vector<uint8_t> encode_text(const std::string& text);
std::vector<uint8_t> encode_array_header(size_t count);
std::vector<uint8_t> encode_map_header(size_t count);

const Value* map_get(const Value& map, int64_t key);
std::string value_as_text(const Value& value);
std::vector<uint8_t> value_as_bytes(const Value& value);

} // namespace fido::cbor
