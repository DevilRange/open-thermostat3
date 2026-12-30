#pragma once

#include <bit>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>

#include "vectors.h"

/// Reading of the files specs/vectors/04-*.json (format: spec 04, section 8). The bits of a number count.
namespace ot3::test {

/// A float written as "hex bits=value".
inline float float_of(const json::Value& value) {
    const std::string_view text = value.text();
    return std::bit_cast<float>(hexadecimal(text.substr(0, text.find('='))));
}

/// The bits of a float. All NaN are equal: the original knows only "no value", not where it came from.
inline std::uint32_t bits(float value) {
    return value != value ? std::bit_cast<std::uint32_t>(std::numeric_limits<float>::quiet_NaN())
                          : std::bit_cast<std::uint32_t>(value);
}

/// The rows of a table, after a check of its column names and size: a changed file must not be misread.
inline const std::vector<json::Value>& rows_of(const json::Value& table, std::string_view fields, std::size_t count) {
    std::string names;
    for (const json::Value& field : table["fields"].items()) {
        names += (names.empty() ? "" : ", ") + field.text();
    }
    if (names != fields || table["rows"].size() != count) {
        throw std::runtime_error("unexpected table, " + std::to_string(table["rows"].size()) + " rows of " + names);
    }
    return table["rows"].items();
}

}  // namespace ot3::test
