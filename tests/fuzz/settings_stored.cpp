#include <bitset>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>

#include "accepted.h"
#include "fuzz_check.h"
#include "memory_storage.h"
#include "ot3/json_reader.h"
#include "ot3/room_limits.h"
#include "ot3/settings_backup.h"
#include "ot3/settings_checks.h"
#include "ot3/settings_effects.h"
#include "ot3/settings_requests.h"
#include "ot3/settings_storage.h"
#include "settings_original.h"

namespace {

using namespace ot3::settings;
using ot3::test::Accepted;
using ot3::test::FlashInMemory;
using ot3::test::require;
using enum ot3::JsonReading;

Accepted value_loaded("stored value that is not the default loaded");

struct TextOfSink final : TextSink {
    bool put(std::string_view piece) override {
        text += piece;
        return true;
    }
    std::string text;
};

/// The input is a list of entries: number of the key, type, two bytes of length, content.
void fill(FlashInMemory& storage, std::span<const std::uint8_t> input) {
    constexpr std::size_t kHead = 4;
    constexpr std::size_t kOldKeys = 3;
    while (input.size() >= kHead) {
        const std::size_t key = input[0] % (kCount + kOldKeys);
        const auto type = static_cast<ot3::StoredType>(input[1] % 6);
        const std::size_t length = std::min<std::size_t>((input[2] * 256U + input[3]) % 4000, input.size() - kHead);
        const auto content = std::as_bytes(input.subspan(kHead, length));
        const char* old_keys[] = {"floorModeTemp", "floorModeHi", "floorModeLo"};
        const std::string name = key < kCount ? std::string(kTable[key].key) : old_keys[key - kCount];
        auto& entries = key < kCount && is_ours(kTable[key].id) ? storage.ours.entries : storage.entries;
        entries[name] = {type, {content.begin(), content.end()}};
        input = input.subspan(kHead + length);
    }
}

bool alike(const Value& left, const Value& right) {
    const float* old_number = std::get_if<float>(&left);
    if (old_number == nullptr) {
        return left == right;
    }
    // The original's way to read numbers loses the last digits.
    const float read_back = std::get<float>(right);
    return std::isfinite(read_back) && std::fabs(*old_number - read_back) <= 1e-6F + std::fabs(*old_number) * 1e-6F;
}

/// What is in use after a start can be used, and what cannot has its default (docs/design-decisions.md, 59).
void check_loaded(const Settings& settings, const Row& row, bool was_unusable) {
    const Value value = settings.value(row.id);
    const bool is_empty_schedule = row.id == Id::Schedule && value == Value(std::string_view());
    require(is_empty_schedule || is_usable(row.id, value, {}));
    switch (row.id) {
        case Id::RoomSp:        // follows its limits
        case Id::MqttIdTopics:  // follows the broker
        case Id::Tz:            // stays and acts as UTC
            return;
        case Id::DhwMode:
            require(!was_unusable || value == row.standard || value == Value(std::string_view("off")));
            return;
        default:
            require(!was_unusable || value == row.standard);
    }
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    FlashInMemory storage;
    fill(storage, {data, size});
    // Without the checks everything that can be stored comes back from a backup.
    constexpr SettingsDeviations kUnchecked = ot3::test::only_one(&SettingsDeviations::finite_numbers_only);
    const auto settings = std::make_unique<Settings>();
    require(load_settings(*settings, storage, kUnchecked).none());
    require(settings->unsaved().none() && settings->revision() == 0);
    require(storage.entries.contains("mqttIdTopics"));

    TextOfSink backup;
    require(write_backup(*settings, backup));
    require(ot3::is_json(backup.text, AsTheOriginal));
    const auto restored = std::make_unique<Settings>();
    require(restore_backup(*restored, backup.text, kUnchecked).refusal == Refusal::None);
    for (const Row& row : kTable) {
        require(alike(settings->value(row.id), restored->value(row.id)));
    }

    const auto checked = std::make_unique<Settings>();
    const std::bitset<kCount> unusable = load_settings(*checked, storage, {});
    for (const Row& row : kTable) {
        check_loaded(*checked, row, unusable[index_of(row.id)]);
        value_loaded.count_if(checked->value(row.id) != row.standard);
    }
    const float room_c = checked->get<Id::RoomSp>();
    require(room_c == kept_within_room_limits(*checked, room_c));
    const RestoreOutcome outcome = restore_backup(*checked, backup.text, {});
    require(outcome.refusal == Refusal::None);
    require(outcome.page_is_open == (checked->get<Id::WebAuthEn>() && !login_is_on(*checked, {})));

    FlashInMemory copy;
    Saver saver;
    require(saver.pass(*restored, copy, 0, {}).none());
    require(saver.pass(*restored, copy, 5000, {}).none());
    require(restored->unsaved().none());
    return 0;
}
