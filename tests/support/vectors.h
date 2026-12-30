#pragma once

#include <charconv>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include "json.h"

/// What the files in specs/vectors/ have in common. Test code only: anything unexpected throws and so fails the test.
namespace ot3::test {

/// Reads specs/vectors/NAME.
inline json::Value load_vectors(const std::string& name) {
    return json::load(std::string(OT3_VECTOR_DIR) + "/" + name);
}

/// A word of up to 32 bits written in hexadecimal.
inline std::uint32_t hexadecimal(std::string_view text) {
    constexpr int kBase = 16;
    std::uint32_t bits = 0;
    const auto [rest, error] = std::from_chars(text.data(), text.data() + text.size(), bits, kBase);
    if (error != std::errc{} || rest != text.data() + text.size()) {
        throw std::runtime_error("not a hexadecimal number: " + std::string(text));
    }
    return bits;
}

/// Bytes written in hexadecimal, two digits each.
inline std::vector<std::uint8_t> bytes_of(std::string_view text) {
    if (text.size() % 2 != 0) {
        throw std::runtime_error("half a byte: " + std::string(text));
    }
    std::vector<std::uint8_t> result;
    for (std::size_t i = 0; i < text.size(); i += 2) {
        result.push_back(static_cast<std::uint8_t>(hexadecimal(text.substr(i, 2))));
    }
    return result;
}

/// A number, where null stands for NaN and "inf" and "-inf" for the infinities.
inline double number_or_nan(const json::Value& value) {
    if (value.is_null()) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    if (value.type() == json::Value::Type::String) {
        const double infinity = std::numeric_limits<double>::infinity();
        return value.text() == "inf"    ? infinity
               : value.text() == "-inf" ? -infinity
                                        : throw std::runtime_error("not a number: " + value.text());
    }
    return value.number();
}

inline float single_or_nan(const json::Value& value) {
    return static_cast<float>(number_or_nan(value));
}

/// A switch, written as true and false or as 1 and 0.
inline bool flag_of(const json::Value& value) {
    return value.integer<int>() != 0;
}

}  // namespace ot3::test
