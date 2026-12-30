// A power cut while settings are saved (B166), on the storage of the build for the house: ESP-IDF's code with
// Espressif's repair (firmware/patches). Decimals are stored as a blob, whose two parts are written one after the
// other.
#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <optional>
#include <random>
#include <string>
#include <vector>

#include "nvs_storage.hpp"
#include "sim/flash.h"
#include "sim/storage_area.h"

namespace ot3::test {
namespace {

using nvs::ItemType;
using Bytes = std::vector<std::uint8_t>;

constexpr const char* kKey = "roomTemp";

/// The storage from one start of the thermostat to the next.
class Settings {
public:
    explicit Settings(Flash& flash) : area_(flash), storage_(&area_) {
        REQUIRE(storage_.init(0, StorageArea::kPages) == ESP_OK);
        REQUIRE(storage_.createOrOpenNamespace("ot-thermostat", true, space_) == ESP_OK);
    }

    [[nodiscard]] bool save(const std::string& key, ItemType type, const Bytes& value) {
        return storage_.writeItem(space_, type, key.c_str(), value.data(), value.size()) == ESP_OK;
    }

    [[nodiscard]] std::optional<Bytes> read(const std::string& key, ItemType type) {
        std::size_t size = sizeof(std::uint32_t);
        if (type != ItemType::U32 && storage_.getItemDataSize(space_, type, key.c_str(), size) != ESP_OK) {
            return std::nullopt;
        }
        Bytes value(size);
        if (storage_.readItem(space_, type, key.c_str(), value.data(), size) != ESP_OK) {
            return std::nullopt;
        }
        return value;
    }

private:
    StorageArea area_;
    nvs::Storage storage_;
    std::uint8_t space_ = 0;
};

Bytes bytes_of(float value) {
    Bytes bytes(sizeof(value));
    std::memcpy(bytes.data(), &value, sizeof(value));
    return bytes;
}

/// A thermostat that has saved the value among so many others, before the power cuts.
void fill(Flash& flash, const Bytes& value, int others) {
    flash.repair();
    flash.place(0, Bytes(StorageArea::kBytes, 0xFF));
    Settings settings(flash);
    REQUIRE(settings.save(kKey, ItemType::BLOB, value));
    for (int i = 0; i < others; ++i) {
        REQUIRE(settings.save("other" + std::to_string(i), ItemType::U32, {1, 2, 3, 4}));
    }
    flash.remember();
}

/// Saves the value; the power goes at this change of the flash. False if it was over before.
bool is_cut_while_saving(Flash& flash, std::size_t change, Remains remains, const Bytes& value) {
    flash.rewind();
    Settings settings(flash);
    flash.cut_power_at(change, remains);
    try {
        const bool is_saved = settings.save(kKey, ItemType::BLOB, value);  // CHECK would catch the power cut
        CHECK(is_saved);
    } catch (const PowerCut&) {
        return true;
    }
    return false;
}

TEST_CASE("a power cut while a decimal is saved leaves the old or the new one, however full the page is (B166)") {
    constexpr int kEntriesOfPage = 126;
    const Bytes before = bytes_of(20.5F);
    const Bytes after = bytes_of(21.0F);
    Flash flash;
    for (int others = 0; others < kEntriesOfPage; ++others) {
        CAPTURE(others);
        fill(flash, before, others);
        for (const Remains remains : {Remains::Nothing, Remains::Half}) {
            CAPTURE(static_cast<int>(remains));
            std::size_t change = 0;
            for (; is_cut_while_saving(flash, change, remains, after); ++change) {
                CAPTURE(change);
                const auto value = Settings(flash).read(kKey, ItemType::BLOB);
                CHECK((value == before || value == after));
            }
            CHECK(change >= 8);  // so many changes has one save at least
        }
    }
}

/// Thirty settings of all kinds and what they must be.
class Household {
public:
    explicit Household(unsigned seed) : random_(seed) {}

    /// Saves until the power goes, then starts again, also with cuts during that start.
    void live_until_power_cut(Flash& flash) {
        std::size_t open = kSettings;  // the one that is being saved
        Bytes next;
        try {
            flash.cut_power_at(random_() % 80, random_() % 2 == 0 ? Remains::Nothing : Remains::Half);
            Settings settings(flash);
            while (true) {
                open = random_() % kSettings;
                next = any_value(kind_of(open));
                const bool is_saved = settings.save(key_of(open), kind_of(open), next);
                REQUIRE(is_saved);
                values_[open] = next;
                open = kSettings;
            }
        } catch (const PowerCut&) {
            check(flash, open, next);
        }
    }

private:
    static constexpr std::size_t kSettings = 30;

    static ItemType kind_of(std::size_t setting) {
        constexpr std::array kKinds = {ItemType::U32, ItemType::BLOB, ItemType::SZ};
        return kKinds[setting % kKinds.size()];
    }
    static std::string key_of(std::size_t setting) { return "setting" + std::to_string(setting); }

    Bytes any_value(ItemType kind) {
        constexpr std::size_t kNumber = 4;
        const bool is_long = kind != ItemType::U32 && random_() % 4 == 0;
        Bytes value(is_long ? kNumber + random_() % 300 : kNumber);
        std::ranges::generate(value, [this] { return static_cast<std::uint8_t>(1 + random_() % 255); });
        if (kind == ItemType::SZ) {
            value.back() = 0;
        }
        return value;
    }

    void check(Flash& flash, std::size_t open, const Bytes& next) {
        flash.repair();
        Settings settings(flash);
        for (std::size_t i = 0; i < kSettings; ++i) {
            CAPTURE(i);
            const auto value = settings.read(key_of(i), kind_of(i));
            if (i == open && value == next) {
                values_[i] = next;
            }
            CHECK(value == values_[i]);
        }
    }

    std::mt19937 random_;
    std::array<std::optional<Bytes>, kSettings> values_;
};

TEST_CASE(
    "many settings of all kinds through many power cuts: none is lost, none changes, the storage never fills up") {
    constexpr unsigned kLives = 40;
    constexpr int kCuts = 60;
    for (unsigned seed = 0; seed < kLives; ++seed) {
        CAPTURE(seed);
        Flash flash;
        Household household(seed);
        for (int cut = 0; cut < kCuts; ++cut) {
            CAPTURE(cut);
            household.live_until_power_cut(flash);
        }
    }
}

}  // namespace
}  // namespace ot3::test
