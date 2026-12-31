#pragma once

#include <cstddef>
#include <optional>
#include <span>
#include <string_view>

#include "memory_storage.h"
#include "ot3/storage.h"

namespace ot3::test {

/// The power goes after some changes of the flash, which all places with the same counter count together.
class CutStorage final : public Storage {
public:
    CutStorage(EntriesInMemory& target, int& writes_left) : target_(target), writes_left_(writes_left) {}

    std::optional<std::size_t> read(std::string_view key, StoredType type, std::span<std::byte> target) override {
        return target_.read(key, type, target);
    }
    bool write(std::string_view key, StoredType type, std::span<const std::byte> content) override {
        return --writes_left_ < 0 || target_.write(key, type, content);
    }
    void erase(std::string_view key) override {
        if (--writes_left_ >= 0) {
            target_.erase(key);
        }
    }
    Presence look_for(std::string_view key) override { return target_.look_for(key); }

private:
    EntriesInMemory& target_;
    int& writes_left_;
};

}  // namespace ot3::test
