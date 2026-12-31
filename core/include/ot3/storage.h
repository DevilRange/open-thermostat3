#pragma once

#include <array>
#include <bit>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace ot3 {

/// How the flash storage (NVS of ESP-IDF) keeps an entry.
enum class StoredType : std::uint8_t { U8, I32, U32, I64, Blob, Text };

/// `Unknown`: the storage is not open or could not be read.
enum class Presence : std::uint8_t { Missing, There, Unknown };

/// One namespace of the flash storage. The device build implements it with NVS, the tests with a map.
/// Numbers are little endian; a text comes and goes without a terminating zero.
class Storage {
public:
    Storage() = default;
    Storage(const Storage&) = delete;
    Storage& operator=(const Storage&) = delete;
    Storage(Storage&&) = delete;
    Storage& operator=(Storage&&) = delete;

    /// Longest text that NVS keeps.
    static constexpr std::size_t kLongestText = 3999;

    /// Copies the entry into `target` and returns its size. Nothing if there is no such entry, if it has another type
    /// or if it is larger than `target`.
    [[nodiscard]] virtual std::optional<std::size_t> read(std::string_view key, StoredType type,
                                                          std::span<std::byte> target) = 0;
    /// Writes the entry and commits it. False if it could not be stored, for example a text above kLongestText.
    [[nodiscard]] virtual bool write(std::string_view key, StoredType type, std::span<const std::byte> content) = 0;
    /// Removes the entry, of whatever type. Does nothing if there is none.
    virtual void erase(std::string_view key) = 0;
    /// Whether there is an entry, of whatever type. read() cannot tell a missing entry from one that it could not read.
    [[nodiscard]] virtual Presence look_for(std::string_view key) = 0;

protected:
    ~Storage() = default;
};

static_assert(std::endian::native == std::endian::little, "numbers are stored in the byte order of the original");

/// The entries of the original in one of its namespaces, and ours, which never go there: its area is nearly full, and a
/// full one saves nothing any more (docs/features/F11, B.2). If ours cannot be opened, nothing can be read or written
/// there, and that must not disturb the entries of the original.
class StoragePair {
public:
    StoragePair(Storage& original, Storage& ours) : original_(&original), ours_(&ours) {}

    [[nodiscard]] Storage& original() const { return *original_; }
    [[nodiscard]] Storage& ours() const { return *ours_; }

private:
    Storage* original_;
    Storage* ours_;
};

/// The storage form of a number: a float is a blob of 4 bytes (spec 03a, 4.1).
template <typename Number>
[[nodiscard]] constexpr StoredType stored_type() {
    if constexpr (std::same_as<Number, std::uint8_t>) {
        return StoredType::U8;
    } else if constexpr (std::same_as<Number, std::int32_t>) {
        return StoredType::I32;
    } else if constexpr (std::same_as<Number, std::uint32_t>) {
        return StoredType::U32;
    } else if constexpr (std::same_as<Number, std::int64_t>) {
        return StoredType::I64;
    } else {
        static_assert(std::same_as<Number, float>, "this type is not stored");
        return StoredType::Blob;
    }
}

/// The stored number, or nothing if the entry is missing or has another type or size.
template <typename Number>
[[nodiscard]] std::optional<Number> read_number(Storage& storage, std::string_view key) {
    std::array<std::byte, sizeof(Number)> bytes{};
    if (storage.read(key, stored_type<Number>(), bytes) != sizeof(Number)) {
        return std::nullopt;
    }
    return std::bit_cast<Number>(bytes);
}

template <typename Number>
[[nodiscard]] bool write_number(Storage& storage, std::string_view key, Number value) {
    return storage.write(key, stored_type<Number>(), std::bit_cast<std::array<std::byte, sizeof(Number)>>(value));
}

}  // namespace ot3
