#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "ot3/storage.h"

namespace ot3::test {

/// One namespace of the flash storage in a map. Refuses what NVS refuses: texts above 3999 characters.
class EntriesInMemory : public Storage {
public:
    struct Entry {
        StoredType type = StoredType::U8;
        std::vector<std::byte> content;
        bool operator==(const Entry&) const = default;
    };

    std::optional<std::size_t> read(std::string_view key, StoredType type, std::span<std::byte> target) override {
        const auto found = entries.find(std::string(key));
        if (found == entries.end() || unreadable_keys.contains(found->first) || found->second.type != type ||
            found->second.content.size() > target.size()) {
            return std::nullopt;
        }
        std::ranges::copy(found->second.content, target.begin());
        return found->second.content.size();
    }

    bool write(std::string_view key, StoredType type, std::span<const std::byte> content) override {
        if (broken_keys.contains(std::string(key)) || (type == StoredType::Text && content.size() > kLongestText)) {
            return false;
        }
        entries[std::string(key)] = {type, {content.begin(), content.end()}};
        written.emplace_back(key);
        return true;
    }

    void erase(std::string_view key) override { entries.erase(std::string(key)); }

    Presence look_for(std::string_view key) override {
        if (unreadable_keys.contains(std::string(key))) {
            return Presence::Unknown;
        }
        return entries.contains(std::string(key)) ? Presence::There : Presence::Missing;
    }

    template <typename Number>
    void put(const std::string& key, Number value) {
        std::vector<std::byte> bytes(sizeof(Number));
        std::memcpy(bytes.data(), &value, sizeof(Number));
        entries[key] = {stored_type<Number>(), bytes};
    }
    void put_text(const std::string& key, std::string_view text) {
        const auto bytes = std::as_bytes(std::span(text));
        entries[key] = {StoredType::Text, {bytes.begin(), bytes.end()}};
    }
    template <typename Number>
    std::optional<Number> number(const std::string& key) {
        return read_number<Number>(*this, key);
    }
    std::optional<std::string> text(const std::string& key) const {
        const auto found = entries.find(key);
        if (found == entries.end() || found->second.type != StoredType::Text) {
            return std::nullopt;
        }
        std::string result;
        for (const std::byte byte : found->second.content) {
            result += static_cast<char>(byte);
        }
        return result;
    }

    std::map<std::string, Entry> entries;
    std::vector<std::string> written;       ///< the keys in the order of the writes
    std::set<std::string> broken_keys;      ///< writing these fails
    std::set<std::string> unreadable_keys;  ///< reading these fails, whether they are there or not

protected:
    ~EntriesInMemory() = default;
};

class MemoryStorage final : public EntriesInMemory {};

/// Both places: this is the one of the original, and ours stands beside it.
struct FlashInMemory final : EntriesInMemory {
    operator StoragePair() { return {*this, ours}; }

    MemoryStorage ours;
};

}  // namespace ot3::test
