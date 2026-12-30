#include <doctest/doctest.h>

#include <fstream>
#include <iterator>
#include <string>
#include <variant>

#include "ot3/json_reader.h"
#include "ot3/settings_config.h"
#include "request_bench.h"

namespace {

using namespace ot3::settings;
using ot3::test::id_of;
using ot3::test::kAsTheOriginal;
using ot3::test::replay;
using ot3::test::to_json;
using ot3::test::value_for;
using enum ot3::JsonReading;

const ot3::json::Value& vectors() {
    static const ot3::json::Value kVectors = ot3::test::load_vectors("03-settings.json");
    return kVectors;
}

TEST_CASE("save_config_effects") {
    REQUIRE(vectors()["save_config_effects"].size() == 29);
    for (const auto& run : vectors()["save_config_effects"].items()) {
        replay(run);
    }
}

TEST_CASE("other_requests") {
    REQUIRE(vectors()["other_requests"].size() == 30);
    for (const auto& run : vectors()["other_requests"].items()) {
        replay(run);
    }
}

/// A value that is not the default and that no row of the vectors sends.
Value other_value(Id id) {
    switch (type_of(id)) {
        case Type::Flag:
            return !std::get<bool>(row_of(id).standard);
        case Type::Byte:
            return std::uint8_t{77};
        case Type::Whole:
            return 77;
        case Type::Number:
            return 7.75F;
        case Type::Text:
            break;
    }
    return "another text";
}

TEST_CASE("save_config_fields: every field with 21 values") {
    std::size_t values = 0;
    REQUIRE(vectors()["save_config_fields"].members().size() == 71);
    for (const auto& [field, expected] : vectors()["save_config_fields"].members()) {
        const Id id = id_of(expected["key"].text());
        for (const auto& row : expected["stored"].items()) {
            const std::string body = "{\"" + field + "\":" + to_json(row[0]) + "}";
            CAPTURE(body);
            Settings settings;
            (void)save_config(settings, body, kAsTheOriginal);
            CHECK(settings.value(id) == value_for(id, row[1]));
            Settings changed_before;
            REQUIRE(changed_before.set(id, other_value(id)));
            (void)save_config(changed_before, body, kAsTheOriginal);
            CHECK(changed_before.value(id) == value_for(id, row[1]));
            ++values;
        }
        for (const auto& value : expected["ignored"].items()) {
            const std::string body = "{\"" + field + "\":" + to_json(value) + "}";
            CAPTURE(body);
            Settings settings;
            (void)save_config(settings, body, kAsTheOriginal);
            CHECK(settings.revision() == 0);
            ++values;
        }
    }
    CHECK(values == 71 * 21);
}

/// The JSON text of the file, because the reader of the tests does not keep the difference between 2 and 2.0.
std::string file_text() {
    std::ifstream file(std::string(OT3_VECTOR_DIR) + "/03-settings.json", std::ios::binary);
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

TEST_CASE("save_config_limits") {
    const std::string text = file_text();
    std::size_t rows = 0;
    ot3::JsonMembers fields(ot3::find_member({text, AsTheOriginal}, "save_config_limits").raw, AsTheOriginal);
    while (const auto field = fields.next()) {
        const std::string name(field->name);
        const auto& expected = vectors()["save_config_limits"][name];
        ot3::JsonItems sent_rows(field->value.raw, AsTheOriginal);
        for (std::size_t i = 0; const auto row = sent_rows.next(); ++i) {
            const std::string body =
                "{\"" + name + "\":" + std::string(ot3::JsonItems(row->raw, AsTheOriginal).next()->raw) + "}";
            CAPTURE(body);
            Settings settings;
            (void)save_config(settings, body, kAsTheOriginal);
            const Id id = id_of(vectors()["save_config_fields"][name]["key"].text());
            const auto& after = expected[i][1];
            if (after.type() == ot3::json::Value::Type::String) {
                CHECK(settings.revision() == 0);
            } else {
                CHECK(settings.value(id) == value_for(id, after));
            }
            ++rows;
        }
    }
    CHECK(rows == 6 + 6 + 5 + 4 + 5);
}

TEST_CASE("sensor_offset_steps") {
    REQUIRE(vectors()["sensor_offset_steps"].size() == 20);
    for (const auto& row : vectors()["sensor_offset_steps"].items()) {
        const std::string body =
            R"({"intSensorOffset":)" + to_json(row[0]) + R"(,"extSensorOffset":)" + to_json(row[0]) + "}";
        CAPTURE(body);
        Settings settings;
        (void)save_config(settings, body, kAsTheOriginal);
        CHECK(settings.get<Id::IntSensOffs>() == row[1].integer<std::uint8_t>());
        CHECK(settings.get<Id::ExtSensOffs>() == row[1].integer<std::uint8_t>());
    }
}

/// The part of 03-http.json that is about broken JSON.
TEST_CASE("requests of 03-http.json: what was read before a break counts") {
    const ot3::json::Value http = ot3::test::load_vectors("03-http.json");
    std::size_t runs = 0;
    for (const auto& run : http["requests"].items()) {
        const bool is_text = run["body"].type() == ot3::json::Value::Type::String;
        if (run["url"].text() == "/save-config" && is_text && run["status"].text() == "200 OK") {
            Settings settings;
            (void)save_config(settings, run["body"].text(), kAsTheOriginal);
            CAPTURE(run["body"].text());
            const auto* ch_min = run["changes"].find("chMin");
            CHECK(settings.get<Id::ChMin>() == (ch_min == nullptr ? 0.0F : ot3::test::single_or_nan(*ch_min)));
            ++runs;
        }
    }
    CHECK(runs == 6);
}

}  // namespace
