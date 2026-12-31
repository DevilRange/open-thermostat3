// F02 by MQTT: `ExhaustTemp` of the state message (docs/features/F02-exhaust-temperature-format.md, "As agreed").
#include <doctest/doctest.h>

#include <array>
#include <cstdint>
#include <string>

#include "json.h"
#include "mqtt_fixes.h"
#include "ot3/mqtt_state.h"

namespace {

using namespace ot3::mqtt;
using ot3::link::ExhaustFormat;

struct Bench {
    std::string message() {
        const auto text = write_state(id, settings, live, false, fixes, buffer);
        REQUIRE(text.has_value());
        return std::string(*text);
    }
    /// The value alone, as it stands in the message.
    std::string exhaust() {
        const std::string text = message();
        const std::string name = "\"ExhaustTemp\":";
        const auto start = text.find(name) + name.size();
        return text.substr(start, text.find(',', start) - start);
    }

    DeviceId id{MacAddress{1, 2, 3, 4, 5, 6}};
    ot3::settings::Settings settings;
    LiveValues live;
    MqttDeviations fixes;
    std::array<char, 4096> buffer{};
};

constexpr std::array<std::int16_t, 7> kNumbers = {-32'768, -41, -1, 0, 80, 14'080, 32'767};

TEST_CASE("F02: with the switch off the boiler's number is told as the original does, but none that it never sent") {
    Bench bench;
    for (const std::int16_t number : kNumbers) {
        CAPTURE(number);
        bench.live.boiler.exhaust_c = number;
        bench.live.boiler.exhaust_is_known = true;
        CHECK(bench.exhaust() == std::to_string(number));
        bench.live.boiler.exhaust_is_known = false;
        CHECK(bench.exhaust() == "null");
    }
    bench.live.boiler_lost = true;
    CHECK(bench.exhaust() == "null");
    bench.fixes = ot3::test::kMqttOriginal;
    CHECK(bench.exhaust() == "\"\"");
}

TEST_CASE("F02: with the switch on the temperature is told in the format of this boiler, and no value without it") {
    struct Row {
        ExhaustFormat format;
        std::int16_t number;
        const char* told;
    };
    constexpr Row kRows[] = {
        {ExhaustFormat::Unknown, 14'080, "null"},  {ExhaustFormat::Unknown, 80, "null"},
        {ExhaustFormat::Fraction, 14'080, "55"},   {ExhaustFormat::Fraction, 9'881, "39"},
        {ExhaustFormat::Fraction, -2'560, "-10"},  {ExhaustFormat::Standard, 80, "80"},
        {ExhaustFormat::Standard, 14'080, "null"},
    };
    Bench bench;
    for (const Row& row : kRows) {
        CAPTURE(row.number);
        bench.live.boiler.exhaust_format = row.format;
        bench.live.boiler.exhaust_c = row.number;
        bench.live.boiler.exhaust_is_known = true;
        bench.live.boiler_lost = false;
        CHECK(bench.exhaust() == row.told);
        bench.live.boiler.exhaust_is_known = false;  // DATA-INVALID
        CHECK(bench.exhaust() == "null");
        bench.live.boiler.exhaust_is_known = true;
        bench.live.boiler_lost = true;
        CHECK(bench.exhaust() == "null");
    }
}

TEST_CASE("F02: the switch changes nothing else in the message") {
    Bench bench;
    bench.live.boiler.exhaust_c = 14'080;
    bench.live.boiler.exhaust_is_known = true;
    std::string original = bench.message();
    const std::string raw = "\"ExhaustTemp\":14080,";
    REQUIRE(original.find(raw) != std::string::npos);
    bench.live.boiler.exhaust_format = ExhaustFormat::Fraction;
    CHECK(bench.message() == original.replace(original.find(raw), raw.size(), "\"ExhaustTemp\":55,"));
}

}  // namespace
