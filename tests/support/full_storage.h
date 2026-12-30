#pragma once

#include <cstddef>
#include <span>
#include <string_view>

#include "memory_storage.h"

namespace ot3::test {

/// A storage with few free places. As in NVS a new value is written before the old one goes, so also a setting that is
/// there already needs free places: 1 for a number, 3 for a float, 1 for a text and 1 more for each 32 bytes of it.
class FullStorage final : public EntriesInMemory {
public:
    bool write(std::string_view key, StoredType type, std::span<const std::byte> content) override {
        const int wanted = places(type, content.size());
        if (wanted > free_places) {
            return false;
        }
        const int before = used();
        const bool is_written = EntriesInMemory::write(key, type, content);
        free_places -= used() - before;
        return is_written;
    }
    void erase(std::string_view key) override {
        const int before = used();
        EntriesInMemory::erase(key);
        free_places += before - used();
    }

    int free_places = 0;

private:
    static int places(StoredType type, std::size_t size) {
        constexpr std::size_t kPlace = 32;
        constexpr int kFloat = 3;
        if (type == StoredType::Text) {
            return 1 + static_cast<int>((size + kPlace) / kPlace);
        }
        return type == StoredType::Blob ? kFloat : 1;
    }
    [[nodiscard]] int used() const {
        int sum = 0;
        for (const auto& [key, entry] : entries) {
            sum += places(entry.type, entry.content.size());
        }
        return sum;
    }
};

}  // namespace ot3::test
