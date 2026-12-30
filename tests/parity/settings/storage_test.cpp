#include <doctest/doctest.h>

#include <map>
#include <string>
#include <vector>

#include "ot3/json_reader.h"
#include "ot3/settings_backup.h"
#include "ot3/settings_storage.h"
#include "request_bench.h"

namespace {

using namespace ot3::settings;
using ot3::test::entry_of;
using ot3::test::FlashInMemory;
using ot3::test::id_of;
using ot3::test::kAsTheOriginal;
using ot3::test::kCountOfTheOriginal;
using ot3::test::kTableOfTheOriginal;
using ot3::test::MemoryStorage;
using ot3::test::value_for;

const ot3::json::Value& vectors() {
    static const ot3::json::Value kVectors = ot3::test::load_vectors("03-settings.json");
    return kVectors;
}

struct TextOfSink final : TextSink {
    bool put(std::string_view piece) override {
        text += piece;
        return true;
    }
    std::string text;
};

TEST_CASE("items: keys, types, defaults, order") {
    const auto& items = vectors()["items"].items();
    REQUIRE(items.size() == kCountOfTheOriginal);
    const std::map<std::string, Type> types = {
        {"bool", Type::Flag}, {"u8", Type::Byte}, {"i32", Type::Whole}, {"float", Type::Number}, {"str", Type::Text}};
    const Settings settings;
    for (std::size_t i = 0; i < kCountOfTheOriginal; ++i) {
        const Row& row = kTableOfTheOriginal[i];
        CAPTURE(row.key);
        CHECK(row.key == items[i]["key"].text());
        CHECK(type_of(row.id) == types.at(items[i]["type"].text()));
        CHECK(row.standard == value_for(row.id, items[i]["default"]));
        CHECK(settings.value(row.id) == row.standard);
    }
}

TEST_CASE("storage_load: storage to values and back") {
    REQUIRE(vectors()["storage_load"].size() == 7);
    for (const auto& run : vectors()["storage_load"].items()) {
        CAPTURE(run["case"].text());
        FlashInMemory storage;
        for (const auto& [key, entry] : run["stored"].members()) {
            storage.entries[key] = entry_of(entry);
        }
        Settings settings;
        CHECK(load_settings(settings, storage, kAsTheOriginal).none());
        for (const Row& row : kTable) {
            CAPTURE(row.key);
            const auto* expected = run["values"].find(row.key);
            CHECK(settings.value(row.id) == (expected == nullptr ? row.standard : value_for(row.id, *expected)));
        }
        std::map<std::string, MemoryStorage::Entry> after;
        for (const auto& [key, entry] : run["stored_after"].members()) {
            after[key] = entry_of(entry);
        }
        CHECK(storage.entries == after);
        CHECK(settings.unsaved().none());
    }
}

TEST_CASE("storage_write: form of each type") {
    const std::map<std::string, Value> values = {{"otPrint", true},
                                                 {"HaStatePeriod", std::uint8_t{10}},
                                                 {"ExtSensOffs", std::uint8_t{236}},
                                                 {"mqttPort", 8883},
                                                 {"chMin", 35.0F},
                                                 {"mqttUser", "me"}};
    Settings settings;
    FlashInMemory storage;
    Saver saver;
    for (const auto& [key, value] : values) {
        REQUIRE(settings.set(id_of(key), value));
    }
    CHECK(saver.pass(settings, storage, 0, kAsTheOriginal).none());
    CHECK(saver.pass(settings, storage, 5000, kAsTheOriginal).none());
    REQUIRE(vectors()["storage_write"].members().size() == values.size());
    CHECK(storage.entries.size() == values.size());
    for (const auto& [key, entry] : vectors()["storage_write"].members()) {
        CAPTURE(key);
        CHECK(storage.entries[key] == entry_of(entry));
    }
}

TEST_CASE("save_times_ms: 5 s after the first change") {
    REQUIRE(vectors()["save_times_ms"].size() == 1);
    const auto& run = vectors()["save_times_ms"][0];
    Settings settings;
    FlashInMemory storage;
    Saver saver;
    std::map<std::uint32_t, std::vector<std::string>> written;
    float value = 40.0F;
    for (std::uint32_t now_ms = 0; now_ms <= 20000; ++now_ms) {
        if (const auto* key = run["changes_at_ms"].find(std::to_string(now_ms))) {
            value += 1.0F;
            REQUIRE(settings.set(id_of(key->text()), value));
        }
        CHECK(saver.pass(settings, storage, now_ms, kAsTheOriginal).none());
        if (!storage.written.empty()) {
            written[now_ms] = storage.written;
            storage.written.clear();
        }
    }
    std::map<std::uint32_t, std::vector<std::string>> expected;
    for (const auto& row : run["written"].items()) {
        for (const auto& key : row[1].items()) {
            expected[row[0].integer<std::uint32_t>()].push_back(key.text());
        }
    }
    CHECK(written == expected);
}

TEST_CASE("restart_request_with_unsaved_change: nothing is saved before the restart") {
    const auto& run = vectors()["restart_request_with_unsaved_change"];
    Settings settings;
    FlashInMemory storage;
    Saver saver;
    REQUIRE(settings.set(id_of(run["changed"].text()), 35.0F));
    const auto restart_ms = run["restart_due_ms_after_request"].integer<std::uint32_t>();
    for (std::uint32_t now_ms = 0; now_ms <= restart_ms; ++now_ms) {
        CHECK(saver.pass(settings, storage, now_ms, kAsTheOriginal).none());
    }
    CHECK(storage.written.empty() != ot3::test::flag_of(run["saved_by_the_request"]));
}

std::string schedule_with(int points_a_day) {
    std::string day;
    for (int i = 0; i < points_a_day; ++i) {
        day += (day.empty() ? "" : ",") + std::string(R"({"t":"00:00","v":20})");
    }
    std::string week;
    for (const char* name : {"mo", "tu", "we", "th", "fr", "sa", "su"}) {
        week += (week.empty() ? "\"" : ",\"") + std::string(name) + "\":[" + day + "]";
    }
    return "{" + week + "}";
}

TEST_CASE("long_schedule: used at any length, stored up to 3999 characters") {
    const auto& rows = vectors()["long_schedule"].items();
    REQUIRE(rows.size() == 5);
    for (std::size_t i = 1; i < rows.size(); ++i) {
        const auto& row = rows[i].items();
        const std::string schedule = schedule_with(row[0].integer<int>());
        CAPTURE(schedule.size());
        REQUIRE(schedule.size() == row[1].integer<std::size_t>());
        Settings settings;
        FlashInMemory storage;
        Saver saver;
        CHECK(save_schedule(settings, R"({"skd":)" + schedule + "}", kAsTheOriginal).refusal == Refusal::None);
        CHECK(row[2].integer<int>() == 200);
        CHECK((settings.get<Id::Schedule>() == schedule) == ot3::test::flag_of(row[3]));
        (void)saver.pass(settings, storage, 0, kAsTheOriginal);
        const auto failed = saver.pass(settings, storage, 5000, kAsTheOriginal);
        const bool stored = ot3::test::flag_of(row[4]);
        CHECK(failed[index_of(Id::Schedule)] != stored);
        CHECK((storage.text("schedule") == schedule) == stored);
        settings.set<Id::ChMin>(35.0F);
        (void)saver.pass(settings, storage, 6000, kAsTheOriginal);
        (void)saver.pass(settings, storage, 11000, kAsTheOriginal);
        CHECK((storage.number<float>("chMin") == 35.0F) == ot3::test::flag_of(row[5]));
    }
}

TEST_CASE("left_after_reset, export_keys, export_contains_secrets") {
    Settings settings;
    for (const auto& [key, value] : vectors()["export_contains_secrets"].members()) {
        REQUIRE(settings.set(id_of(key), std::string_view(value.text())));
    }
    TextOfSink sink;
    REQUIRE(write_backup(settings, sink));
    const ot3::json::Value backup = ot3::json::parse(sink.text);
    CHECK(vectors()["export_keys"][0].number() == 1.0);
    CHECK(kCountOfTheOriginal == vectors()["export_keys"][1].integer<std::size_t>());
    REQUIRE(backup.members().size() == kCount);
    for (std::size_t i = 0; i < kCountOfTheOriginal; ++i) {
        const auto& [key, value] = backup.members()[i];
        CHECK(key == vectors()["items"][i]["key"].text());
        CHECK(settings.value(id_of(key)) == value_for(id_of(key), value));
    }
    for (const auto& [key, value] : vectors()["export_contains_secrets"].members()) {
        CHECK(backup[key].text() == value.text());
    }
    reset_to_defaults(settings);
    CHECK(vectors()["left_after_reset"].members().empty());
    for (const Row& row : kTable) {
        CAPTURE(row.key);
        CHECK(settings.value(row.id) == row.standard);
    }
}

}  // namespace
