// What the tool for the first installation reads over the cable (tools/install/last_trial.py): the record of the last
// trial as our firmware writes it, in the storage of the build for the house. The tool's tests read it from a file, so
// that they need no compiler. This test keeps the file equal to what is really written.
#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <span>
#include <string>

#include "nvs_storage.hpp"
#include "ot3/storage.h"
#include "ot3/update/update_record.h"
#include "sim/flash.h"
#include "sim/storage_area.h"

namespace ot3::test {
namespace {

using nvs::ItemType;
using update::Outcome;
using update::ReturnReason;
using update::UpdateRecord;

/// The namespace of the update, as NvsStorage opens it on the device.
class UpdateStorage final : public Storage {
public:
    explicit UpdateStorage(Flash& flash) : area_(flash), storage_(&area_) {
        REQUIRE(storage_.init(0, StorageArea::kPages) == ESP_OK);
        REQUIRE(storage_.createOrOpenNamespace("ot3-update", true, space_) == ESP_OK);
    }

    std::optional<std::size_t> read(std::string_view key, StoredType type, std::span<std::byte> target) override {
        const std::string name(key);
        std::size_t size = target.size();
        if (type == StoredType::Blob &&
            (storage_.getItemDataSize(space_, ItemType::BLOB, name.c_str(), size) != ESP_OK || size > target.size())) {
            return std::nullopt;
        }
        if (storage_.readItem(space_, kind_of(type), name.c_str(), target.data(), size) != ESP_OK) {
            return std::nullopt;
        }
        return size;
    }
    bool write(std::string_view key, StoredType type, std::span<const std::byte> content) override {
        return storage_.writeItem(space_, kind_of(type), std::string(key).c_str(), content.data(), content.size()) ==
               ESP_OK;
    }
    void erase(std::string_view key) override {
        (void)storage_.eraseItem(space_, ItemType::ANY, std::string(key).c_str());
    }
    /// As app::NvsStorage does it.
    Presence look_for(std::string_view key) override {
        const esp_err_t result = storage_.findKey(space_, std::string(key).c_str(), nullptr);
        nvs_stats_t entries{};
        const bool was_read = result == ESP_ERR_NVS_NOT_FOUND && storage_.fillStats(entries) == ESP_OK;
        return result == ESP_OK ? Presence::There : was_read ? Presence::Missing : Presence::Unknown;
    }
    /// From now on the flash cannot be read.
    void lose_flash() { area_.lose(); }

private:
    static ItemType kind_of(StoredType type) {
        return type == StoredType::Blob ? ItemType::BLOB : type == StoredType::U8 ? ItemType::U8 : ItemType::U32;
    }

    StorageArea area_;
    nvs::Storage storage_;
    std::uint8_t space_ = 0;
};

struct End {
    Outcome outcome;
    ReturnReason reason;
    std::uint8_t starts;
};

constexpr std::array kEnds = {
    End{Outcome::Pending, ReturnReason::None, 0},      End{Outcome::Pending, ReturnReason::None, 1},
    End{Outcome::Pending, ReturnReason::None, 3},      End{Outcome::Confirmed, ReturnReason::None, 1},
    End{Outcome::Returned, ReturnReason::Crash, 3},    End{Outcome::Returned, ReturnReason::Stm32, 1},
    End{Outcome::Returned, ReturnReason::Wifi, 1},     End{Outcome::Returned, ReturnReason::Web, 1},
    End{Outcome::Returned, ReturnReason::Settings, 1}, End{Outcome::Returned, ReturnReason::Restarts, 0},
    End{Outcome::Returned, ReturnReason::User, 1},     End{Outcome::Kept, ReturnReason::Wifi, 1},
    End{Outcome::Returned, ReturnReason::Restarts, 1}, End{Outcome::Kept, ReturnReason::Restarts, 1},
};

/// Everything that is stored, in rows of 32 bytes; those that are blank are left out.
std::string rows_of(const Flash& flash) {
    constexpr std::size_t kRow = 32;
    std::string text;
    for (std::size_t at = 0; at < StorageArea::kBytes; at += kRow) {
        const auto row = flash.read(at, kRow);
        if (std::ranges::all_of(row, [](std::uint8_t byte) { return byte == 0xFF; })) {
            continue;
        }
        text += std::format("{:04x} ", at);
        for (const std::uint8_t byte : row) {
            text += std::format("{:02x}", byte);
        }
        text += '\n';
    }
    return text;
}

/// A trial from its first start to this end: the record is written at each start and at the end.
std::string stored_after(const End& end) {
    Flash flash;
    UpdateStorage storage(flash);
    update::RecordStore store(storage);
    REQUIRE(store.works());
    UpdateRecord record;
    REQUIRE(record.from.append("3.0.0"));
    REQUIRE(record.to.append("1.0.0-test"));
    record.build.fill(0xB1);
    record.before.stm32 = true;
    do {
        record.starts = std::min(static_cast<std::uint8_t>(record.starts + 1), end.starts);
        REQUIRE(store.save(record));
    } while (record.starts < end.starts);
    record.outcome = end.outcome;
    record.reason = end.reason;
    REQUIRE(store.save(record));
    return std::format("end {} {} {}\n", static_cast<int>(end.outcome), static_cast<int>(end.reason), end.starts) +
           rows_of(flash);
}

TEST_CASE("the tool for the first installation is tested with the record that our firmware writes") {
    std::string now;
    for (const End& end : kEnds) {
        now += stored_after(end);
    }
    std::ifstream file(OT3_INSTALLER_NOTES);
    const std::string kept{std::istreambuf_iterator<char>(file), {}};
    if (now != kept) {
        const auto place = std::filesystem::temp_directory_path() / "our_notes.txt";
        std::ofstream(place) << now;
        FAIL_CHECK("another form of the record: look whether tools/install/last_trial.py still reads it, then put "
                   << place.string() << " in place of " << OT3_INSTALLER_NOTES);
    }
}

TEST_CASE(
    "the storage library calls what it cannot read missing, only its statistics tell that (NvsStorage::look_for)") {
    Flash flash;
    UpdateStorage storage(flash);
    REQUIRE(write_number(storage, "here", std::uint8_t{1}));
    CHECK(storage.look_for("here") == Presence::There);
    CHECK(storage.look_for("never") == Presence::Missing);
    storage.lose_flash();
    CHECK_FALSE(read_number<std::uint8_t>(storage, "here").has_value());
    CHECK(storage.look_for("here") == Presence::Unknown);
    CHECK(storage.look_for("here") == Presence::Unknown);  // the page is given up, and that stays so
}

}  // namespace
}  // namespace ot3::test
