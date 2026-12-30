// A weather service without a key or a position (B181), and one that is chosen or moved long after the start (B182):
// from the stored settings through the application to the heating curve, Hybrid and the page.
#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <functional>
#include <limits>
#include <optional>
#include <string>
#include <string_view>

#include "boiler_part.h"
#include "cases/boiler_bench.h"
#include "cases/page_bench.h"
#include "cases/trace_lines.h"
#include "ot3/network/hybrid_texts.h"
#include "ot3/weather_client.h"
#include "scenarios.h"
#include "settings_mapping.h"
#include "state_answers.h"

namespace {

using ot3::control::CurveOutside;
using ot3::control::OutsideSource;
using ot3::device_test::BoilerBench;
using ot3::device_test::PageBench;
using ot3::settings::Id;
using Origin = CurveOutside::Origin;

constexpr OutsideSource kBoth[] = {OutsideSource::WeatherApi, OutsideSource::OpenWeatherMap};
constexpr std::uint32_t kStartMs = 5000;

/// A room at 19 degrees.
class ColdRoom final : public ot3::control::BuiltinSensorPort {
public:
    bool initialise() override { return true; }
    bool start_measurement() override { return true; }
    ot3::control::RawMeasurement read_measurement() override {
        constexpr std::uint32_t k19C = 361'759;  // of 2^20 for 200 K, from -50
        return {.status = ot3::control::RawMeasurement::Status::Done, .temperature_raw = k19C, .humidity_raw = 0};
    }
};

/// The main loop as far as the weather needs it. Its time is that of the test.
class Unit {
public:
    Unit(BoilerBench& bench, OutsideSource source) : bench_(bench), page_(bench.part) {
        REQUIRE(page_.values.set(Id::ChMode, std::string_view("heat")));
        page_.values.set<Id::OutTempSrc>(static_cast<std::uint8_t>(source));
    }
    void enter_key(std::string_view key) {
        REQUIRE(page_.values.set(Id::WeatherApi, key));
        REQUIRE(page_.values.set(Id::OpenWeatherApi, key));
    }
    void enter_position(float latitude, float longitude) {
        page_.values.set<Id::LocationLat>(latitude);
        page_.values.set<Id::LocationLng>(longitude);
    }
    /// One pass. Whether a request goes out.
    bool pass(std::uint32_t now_ms) {
        const bool asks = client_.next_request(now_ms, page_.values, true).has_value();
        const auto settings = ot3::app::control_settings(page_.values);
        static_cast<void>(page_.sensors().run(now_ms, settings, true, {}, sensor_));
        return asks;
    }
    void answer(std::uint32_t now_ms, std::optional<float> outside_c) {
        ot3::weather::Outcome outcome;
        if (outside_c.has_value()) {
            outcome.temperatures = {.measured_c = *outside_c, .feels_like_c = *outside_c};
        }
        client_.take(now_ms, outcome, page_.sensors());
    }
    /// The boiler part gets the orders of the last pass and works for so long.
    void heat_for(std::uint32_t duration_ms) {
        ot3::app::BoilerInput input;
        input.orders = page_.sensors().orders();
        input.hybrid = ot3::app::hybrid_settings(page_.values);
        bench_.part.tell(input);
        static_cast<void>(bench_.work_until(bench_.now_ms + duration_ms));
    }
    [[nodiscard]] std::string hybrid_text() const {
        std::array<char, ot3::network::kLongestHybridText> buffer{};
        return std::string(ot3::network::hybrid_state_text(bench_.part.state().hybrid, buffer));
    }
    [[nodiscard]] CurveOutside curve() { return page_.sensors().orders().curve_outside; }
    [[nodiscard]] bool page_has(std::string_view field) {
        const std::string answer = page_.page(ot3::network::write_thermostat_state);
        INFO(answer);
        CAPTURE(field);
        const bool is_there = answer.find(field) != std::string::npos;
        CHECK(is_there);
        return is_there;
    }
    ot3::settings::Settings& values() { return page_.values; }

private:
    BoilerBench& bench_;
    PageBench page_;
    ColdRoom sensor_;
    ot3::weather::Client client_;
};

void for_both(const std::function<void(BoilerBench&, OutsideSource)>& body) {
    for (const OutsideSource source : kBoth) {
        BoilerBench::run({}, [&](BoilerBench& bench) { body(bench, source); });
    }
}

/// The whole program with the curve and WeatherAPI, in a room at 19 degrees: the words of its first 30 s for the
/// boiler.
ot3::device_test::Lines trace_with_position(bool has_position) {
    return ot3::device_test::run_application(
        [=](ot3::sim::Board& board) {
            board.connect_aht20(19.0F);
            auto& settings = board.flash_namespace("ot-thermostat");
            settings["chMode"] = {.type = 's', .content = {'h', 'e', 'a', 't', 0}};
            settings["HeatingAlgo"] = {.type = 'b', .content = {1}};
            settings["OutTempSrc"] = {.type = 'b', .content = {4}};
            settings["weatherApi"] = {.type = 's', .content = {'k', 'e', 'y', 0}};
            if (has_position) {
                settings["locationLat"] = {.type = 'x', .content = {0x00, 0x00, 0x3E, 0x42}};  // 47.5
            }
        },
        30'000);
}

bool asks_for_heat(const ot3::device_test::Lines& trace) {
    constexpr std::uint32_t kHeatingBit = 0x0100;
    const auto status = ot3::device_test::words_with_id(trace, 0);
    return std::ranges::any_of(status, [](std::uint32_t word) { return (word & kHeatingBit) != 0; });
}

}  // namespace

TEST_CASE("the whole program heats at once as at 0 degrees if the weather service has no position (B181)") {
    constexpr std::uint32_t k54C = 0x3600;
    const ot3::device_test::Lines without = trace_with_position(false);
    CHECK(asks_for_heat(without));
    CHECK((ot3::device_test::words_with_id(without, 1).back() & 0xFFFFU) == k54C);
    CHECK_FALSE(asks_for_heat(trace_with_position(true)));  // waits for the first answer, there is no network
}

TEST_CASE("a weather service without a key or a position: not asked, and the curve heats as at 0 degrees (B181)") {
    struct Entries {
        std::string_view key;
        float latitude;
        float longitude;
    };
    constexpr float kNan = std::numeric_limits<float>::quiet_NaN();
    const std::string too_long(300, 'k');
    for (const Entries& entered : {Entries{"", 0.0F, 0.0F}, Entries{"", 47.5F, -19.25F}, Entries{"key", 0.0F, 0.0F},
                                   Entries{too_long, 47.5F, -19.25F}, Entries{"key", 47.5F, kNan}}) {
        for_both([&](BoilerBench& bench, OutsideSource source) {
            Unit unit(bench, source);
            unit.values().set<Id::HeatingAlgo>(static_cast<std::uint8_t>(ot3::control::Algorithm::Curve));
            unit.enter_key(entered.key);
            unit.enter_position(entered.latitude, entered.longitude);
            for (std::uint32_t second = 0; second < 1000; ++second) {
                CHECK_FALSE(unit.pass(kStartMs + (second * 1000)));
                CHECK(unit.curve().origin == Origin::Assumed);
                CHECK(unit.curve().value_c == 0.0F);
            }
            CHECK(unit.page_has(R"("curveOutsideState":"assumed")"));
            CHECK(unit.page_has(R"("weatherapiConnected":false)"));
            CHECK(unit.page_has(R"("openWeatherMapConnected":false)"));
            unit.heat_for(60'000);
            CHECK(bench.part.state().requests.heating);

            unit.enter_key("key");
            unit.enter_position(0.0F, -19.25F);  // on the equator
            CHECK(unit.pass(1'006'000));
            CHECK(unit.curve().origin == Origin::Assumed);
            unit.answer(1'006'500, 7.0F);
            CHECK_FALSE(unit.pass(1'007'000));
            CHECK(unit.curve().value_c == 7.0F);
            CHECK(unit.page_has(R"("curveOutsideState":"live")"));
        });
    }
}

TEST_CASE("Hybrid heats from the room alone while the weather service has no key (B181)") {
    for_both([](BoilerBench& bench, OutsideSource source) {
        Unit unit(bench, source);
        unit.values().set<Id::HeatingAlgo>(static_cast<std::uint8_t>(ot3::control::Algorithm::Hybrid));
        unit.enter_position(47.5F, -19.25F);
        for (std::uint32_t second = 0; second < 20; ++second) {
            CHECK_FALSE(unit.pass(kStartMs + (second * 1000)));  // until the room sensor has a value
        }
        unit.heat_for(60'000);
        CHECK(unit.hybrid_text().substr(0, 5) == "fb-pi");
        unit.enter_key("key");
        CHECK(unit.pass(kStartMs + 20'000));
        unit.answer(kStartMs + 20'500, 7.0F);
        CHECK_FALSE(unit.pass(kStartMs + 21'000));
        unit.heat_for(60'000);
        CHECK(unit.hybrid_text().substr(0, 7) == "ff+trim");
    });
}

TEST_CASE("a weather service is asked at once at any time after the start (B181, B182)") {
    constexpr std::uint32_t kTenthOfDayMs = 8'640'000;
    // Day 10, 24.9, 30 and 49.6, and day 59.7, which is 10 days after the wrap of the counter.
    for (const std::uint32_t tenths : {100U, 249U, 300U, 496U, 597U}) {
        CAPTURE(tenths);
        for_both([&](BoilerBench& bench, OutsideSource source) {
            Unit unit(bench, OutsideSource::Boiler);
            unit.enter_position(47.5F, -19.25F);
            for (std::uint32_t tenth = 0; tenth <= tenths; ++tenth) {
                CHECK_FALSE(unit.pass(kStartMs + (tenth * kTenthOfDayMs)));
            }
            const std::uint32_t now_ms = kStartMs + (tenths * kTenthOfDayMs);
            unit.values().set<Id::OutTempSrc>(static_cast<std::uint8_t>(source));
            CHECK_FALSE(unit.pass(now_ms + 1000));  // no key yet
            unit.enter_key("key");
            CHECK(unit.pass(now_ms + 2000));
            unit.answer(now_ms + 2000, std::nullopt);
            CHECK_FALSE(unit.pass(now_ms + 61'999));
            CHECK(unit.pass(now_ms + 62'000));
            unit.answer(now_ms + 62'000, 7.0F);
            unit.enter_position(48.0F, -19.25F);
            CHECK(unit.pass(now_ms + 63'000));
            unit.answer(now_ms + 63'000, 3.0F);
            CHECK_FALSE(unit.pass(now_ms + 662'999));
            CHECK(unit.curve().value_c == 3.0F);
            CHECK(unit.pass(now_ms + 663'000));
        });
    }
}
