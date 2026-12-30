#pragma once

#include <charconv>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>

#include "json.h"
#include "memory_storage.h"
#include "ot3/settings.h"
#include "settings_original.h"
#include "vectors.h"

namespace ot3::test {

/// A value of the vector files as JSON text again. The file does not tell 2.0 from 2: both become 2.
inline std::string to_json(const json::Value& value) {
    using Type = json::Value::Type;
    std::string result;
    switch (value.type()) {
        case Type::Null:
            return "null";
        case Type::Bool:
            return value.number() != 0.0 ? "true" : "false";
        case Type::Number: {
            char digits[32];
            const auto end = std::to_chars(std::begin(digits), std::end(digits), value.number()).ptr;
            return {std::begin(digits), end};
        }
        case Type::String:
            for (const char character : value.text()) {
                result += character == '"' || character == '\\' ? std::string{'\\', character} : std::string{character};
            }
            return '"' + result + '"';
        case Type::Array:
            for (const json::Value& item : value.items()) {
                result += (result.empty() ? "" : ",") + to_json(item);
            }
            return '[' + result + ']';
        case Type::Object:
            for (const auto& [name, member] : value.members()) {
                result += (result.empty() ? "\"" : ",\"") + name + "\":" + to_json(member);
            }
            return '{' + result + '}';
    }
    throw std::runtime_error("unknown type");
}

inline settings::Id id_of(std::string_view key) {
    const auto id = settings::find_key(key);
    if (!id.has_value()) {
        throw std::runtime_error("unknown key " + std::string(key));
    }
    return *id;
}

/// A value of the vector files in the type of the setting. A text points into `value`.
inline settings::Value value_for(settings::Id id, const json::Value& value) {
    switch (settings::type_of(id)) {
        case settings::Type::Flag:
            return flag_of(value);
        case settings::Type::Byte:
            return value.integer<std::uint8_t>();
        case settings::Type::Whole:
            return value.integer<std::int32_t>();
        case settings::Type::Number:
            return single_or_nan(value);
        case settings::Type::Text:
            break;
    }
    return std::string_view(value.text());
}

/// Puts an entry of the form ["blob", "00000c42"] into the storage.
inline MemoryStorage::Entry entry_of(const json::Value& entry) {
    MemoryStorage storage;
    const std::string& type = entry[0].text();
    if (type == "u8") {
        storage.put("x", entry[1].integer<std::uint8_t>());
    } else if (type == "i32") {
        storage.put("x", entry[1].integer<std::int32_t>());
    } else if (type == "u32") {
        storage.put("x", entry[1].integer<std::uint32_t>());
    } else if (type == "i64") {
        storage.put("x", entry[1].integer<std::int64_t>());
    } else if (type == "str") {
        storage.put_text("x", entry[1].text());
    } else if (type == "blob") {
        MemoryStorage::Entry blob{StoredType::Blob, {}};
        for (const std::uint8_t byte : bytes_of(entry[1].text())) {
            blob.content.push_back(std::byte{byte});
        }
        return blob;
    } else {
        throw std::runtime_error("unknown type " + type);
    }
    return storage.entries["x"];
}

}  // namespace ot3::test
