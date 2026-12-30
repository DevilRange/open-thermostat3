// Weather services: when they are asked (spec 05b, section 8).
#include "ot3/weather_client.h"

#include <doctest/doctest.h>

#include <cstdint>
#include <vector>

#include "original_behaviour.h"
#include "weather_bench.h"

namespace ot3::weather {
namespace {

using namespace test;
using ot3::test::as_the_original;

constexpr Outcome kGood{.temperatures = Temperatures{.measured_c = 7.0F, .feels_like_c = 3.0F}};
constexpr Outcome kBad{.temperatures = std::nullopt, .failure = Failure::WrongKey};

struct Bench {
    explicit Bench(OutsideSource source = OutsideSource::WeatherApi, const Deviations& deviations = {})
        : client(deviations) {
        enter(settings, source);
    }

    bool asks(std::uint32_t now_ms) { return client.next_request(now_ms, settings, online).has_value(); }
    void take(std::uint32_t now_ms, const Outcome& outcome) { client.take(now_ms, outcome, sensors); }
    /// Asks once a second and gets this outcome each time, half a second later. The times of the requests.
    std::vector<std::uint32_t> run(std::uint32_t from_ms, std::uint32_t duration_ms, const Outcome& outcome) {
        std::vector<std::uint32_t> times;
        for (std::uint32_t passed_ms = 0; passed_ms < duration_ms; passed_ms += 1000) {
            if (asks(from_ms + passed_ms)) {
                times.push_back(passed_ms);
                take(from_ms + passed_ms + 500, outcome);
            }
        }
        return times;
    }
    [[nodiscard]] control::OutsideValue weather_api() { return sensors.weather_api().value(false); }

    settings::Settings settings;
    control::SettingsPass sensors{{}};
    Client client;
    bool online = true;
};

TEST_CASE("weather client: at once, then 600 s after each answer") {
    Bench bench;
    CHECK(bench.asks(5000));
    CHECK_FALSE(bench.asks(5000));
    CHECK_FALSE(bench.asks(900'000));  // one at a time
    bench.take(900'000, kGood);
    CHECK_FALSE(bench.asks(1'499'999));
    CHECK(bench.asks(1'500'000));
    bench.take(1'500'000, kGood);
    CHECK_FALSE(bench.asks(1'500'000));
}

TEST_CASE("weather client: 6 s after a failure, but only in the first 5 minutes of the device") {
    Bench bench;
    const std::vector<std::uint32_t> times = bench.run(5000, 24 * 3'600'000, kBad);
    REQUIRE(times.size() > 50);
    CHECK(times[0] == 0);
    CHECK(times[1] == 7000);  // 6 s after the end of the request, in the next pass
    CHECK(times[42] == 294'000);
    CHECK(times[43] == 355'000);  // the 5 minutes ended during the pause
    CHECK(times[44] == 416'000);
    CHECK(times.size() == 43 + 1411);  // in a day
}

TEST_CASE("weather client: exactly 5 minutes still count as the first ones") {
    for (const std::uint32_t late_ms : {0U, 1U}) {
        Bench bench;
        CHECK(bench.asks(5000));
        bench.take(299'000 + late_ms, kBad);
        CHECK(bench.asks(305'000 + late_ms) == (late_ms == 0));
    }
}

TEST_CASE("weather client: 60 s as soon as this service has answered once") {
    Bench bench;
    CHECK(bench.asks(5000));
    bench.take(5000, kGood);
    bench.settings.set<Id::LocationLat>(48.0F);  // another place does not change that
    CHECK(bench.asks(6000));
    bench.take(6000, kBad);
    CHECK_FALSE(bench.asks(65'999));
    CHECK(bench.asks(66'000));
    bench.take(66'000, kBad);
    choose(bench.settings, OutsideSource::OpenWeatherMap);  // which has not answered yet
    CHECK(bench.asks(67'000));
    bench.take(67'000, kBad);
    CHECK_FALSE(bench.asks(72'999));
    CHECK(bench.asks(73'000));
    bench.take(73'000, kGood);
    choose(bench.settings, OutsideSource::WeatherApi);
    CHECK(bench.asks(74'000));
    bench.take(74'000, kBad);
    CHECK_FALSE(bench.asks(80'000));
    choose(bench.settings, OutsideSource::OpenWeatherMap);
    CHECK(bench.asks(81'000));
    bench.take(81'000, kBad);
    CHECK_FALSE(bench.asks(87'000));
    CHECK(bench.asks(141'000));
}

constexpr std::uint32_t kTenthOfDayMs = 8'640'000;
constexpr OutsideSource kBoth[] = {OutsideSource::WeatherApi, OutsideSource::OpenWeatherMap};

/// Asks for nothing until so many tenths of a day after the start, and returns that time.
std::uint32_t wait_with(Bench& bench, OutsideSource source, std::uint32_t tenths) {
    choose(bench.settings, source);
    for (std::uint32_t tenth = 0; tenth <= tenths; ++tenth) {
        CHECK_FALSE(bench.asks(5000 + (tenth * kTenthOfDayMs)));
    }
    return 6000 + (tenths * kTenthOfDayMs);
}

TEST_CASE("weather client: chosen or moved long after the start it asks at once, then in its rhythm (B182)") {
    // Day 10, 24.9, 30 and 49.6, and day 59.7, which is 10 days after the wrap of the counter.
    for (const std::uint32_t tenths : {100U, 249U, 300U, 496U, 597U}) {
        for (const OutsideSource source : kBoth) {
            CAPTURE(tenths);
            Bench bench;
            const std::uint32_t now_ms = wait_with(bench, OutsideSource::Boiler, tenths);
            choose(bench.settings, source);
            CHECK(bench.asks(now_ms));
            bench.take(now_ms, kBad);
            CHECK_FALSE(bench.asks(now_ms + 59'999));
            CHECK(bench.asks(now_ms + 60'000));
            bench.take(now_ms + 60'000, kGood);
            bench.settings.set<Id::LocationLat>(48.0F);
            CHECK(bench.asks(now_ms + 61'000));
            bench.take(now_ms + 61'000, kGood);
            CHECK_FALSE(bench.asks(now_ms + 660'999));
            CHECK(bench.asks(now_ms + 661'000));
        }
    }
}

TEST_CASE("weather client: chosen or moved a minute before the wrap of the counter (B182)") {
    for (const OutsideSource source : kBoth) {
        Bench bench;
        static_cast<void>(wait_with(bench, OutsideSource::Boiler, 497));
        const std::uint32_t before_ms = std::uint32_t{0} - 60'000;
        CHECK_FALSE(bench.asks(before_ms));
        choose(bench.settings, source);
        CHECK(bench.asks(before_ms));
        bench.take(before_ms, kBad);
        CHECK_FALSE(bench.asks(before_ms + 59'999));
        CHECK(bench.asks(0));
        bench.take(1000, kGood);
        CHECK_FALSE(bench.asks(600'999));
        CHECK(bench.asks(601'000));
    }
}

TEST_CASE("weather client: as the original, neither chosen nor moved from day 24.9 to the wrap") {
    constexpr std::uint32_t kHalfMs = 0x8000'0000;
    for (const OutsideSource source : kBoth) {
        Bench early(OutsideSource::Boiler, as_the_original());
        std::uint32_t now_ms = wait_with(early, OutsideSource::Boiler, 100);
        choose(early.settings, source);
        CHECK(early.asks(now_ms));

        Bench late(OutsideSource::Boiler, as_the_original());
        now_ms = wait_with(late, OutsideSource::Boiler, 249);
        choose(late.settings, source);
        for (; now_ms > kHalfMs; now_ms += kTenthOfDayMs / 10) {
            CHECK_FALSE(late.asks(now_ms));
        }
        CHECK(late.asks(now_ms));

        // One that is already asked goes on, until it is moved.
        Bench running(source, as_the_original());
        CHECK(running.asks(kHalfMs - 1));
        running.take(kHalfMs - 1, kGood);
        CHECK(running.asks(kHalfMs + 599'999));
        running.take(kHalfMs + 599'999, kGood);
        running.settings.set<Id::LocationLat>(48.0F);
        CHECK_FALSE(running.asks(kHalfMs + 600'999));
        CHECK_FALSE(running.asks(kHalfMs + 1'200'000));
    }
}

void enter_key(settings::Settings& settings, std::string_view key) {
    CHECK(settings.set(Id::WeatherApi, key));
    CHECK(settings.set(Id::OpenWeatherApi, key));
}

TEST_CASE("weather client: without a key or a position nobody is asked, and the last entry asks at once (B181)") {
    for (const std::uint32_t tenths : {0U, 100U, 249U, 300U, 496U}) {
        for (const OutsideSource source : kBoth) {
            CAPTURE(tenths);
            Bench without_key;
            enter_key(without_key.settings, "");
            std::uint32_t now_ms = wait_with(without_key, source, tenths);
            enter_key(without_key.settings, kKeyA);
            CHECK(without_key.asks(now_ms));

            Bench without_position;
            without_position.settings.set<Id::LocationLat>(0.0F);
            without_position.settings.set<Id::LocationLng>(0.0F);
            now_ms = wait_with(without_position, source, tenths);
            without_position.settings.set<Id::LocationLng>(6.5F);  // on the equator
            CHECK(without_position.asks(now_ms));
        }
    }
}

TEST_CASE("weather client: a deleted key ends the requests, and the answer under way counts for nobody (B181)") {
    for (const OutsideSource source : kBoth) {
        Bench bench(source);
        CHECK(bench.asks(5000));
        enter_key(bench.settings, "");
        CHECK_FALSE(bench.asks(6000));
        bench.take(7000, kGood);
        CHECK_FALSE(bench.weather_api().valid);
        CHECK_FALSE(bench.sensors.open_weather_map().value(false).valid);
        CHECK(bench.run(8000, 3'600'000, kGood).empty());
        enter_key(bench.settings, kKeyA);
        CHECK(bench.asks(3'700'000));
    }
}

TEST_CASE("weather client: as the original, asked without a key and a position, a new key only at its turn") {
    for (const OutsideSource source : kBoth) {
        Bench bench(source, as_the_original());
        bench.settings.set<Id::LocationLat>(0.0F);
        bench.settings.set<Id::LocationLng>(0.0F);
        enter_key(bench.settings, "");
        CHECK(bench.asks(5000));
        bench.take(5000, kBad);
        enter_key(bench.settings, kKeyA);
        CHECK_FALSE(bench.asks(10'999));
        CHECK(bench.asks(11'000));
        bench.take(11'000, kGood);
        enter_key(bench.settings, kKeyB);
        CHECK_FALSE(bench.asks(610'999));
        CHECK(bench.asks(611'000));
        enter_key(bench.settings, kKeyA);  // while a request runs: its answer counts
        CHECK_FALSE(bench.asks(612'000));
        bench.take(613'000, kGood);
        CHECK_FALSE(bench.asks(613'000));
        bench.settings.set<Id::LocationLat>(48.0F);
        CHECK(bench.asks(614'000));
    }
}

TEST_CASE("weather client: only online, and being offline is no failure") {
    Bench bench;
    bench.online = false;
    CHECK_FALSE(bench.asks(5000));
    CHECK_FALSE(bench.asks(6000));
    bench.online = true;
    CHECK(bench.asks(7000));
    bench.take(7000, kGood);
    bench.online = false;
    CHECK_FALSE(bench.asks(606'999));
    CHECK_FALSE(bench.asks(700'000));
    bench.online = true;
    CHECK(bench.asks(700'001));
    bench.take(700'001, kGood);
    bench.online = false;
    CHECK_FALSE(bench.asks(800'000));
    bench.online = true;
    CHECK_FALSE(bench.asks(1'300'000));  // the pause was not shortened either
    CHECK(bench.asks(1'300'001));
}

TEST_CASE("weather client: asks at once when source, key or place change, not for any other setting") {
    Bench bench;
    CHECK(bench.asks(5000));
    bench.take(5000, kGood);
    bench.settings.set<Id::RoomSp>(19.0F);
    bench.settings.set<Id::UsePerceivTemp>(true);
    CHECK(bench.settings.set(Id::OpenWeatherApi, "another"));  // not the one in use
    CHECK_FALSE(bench.asks(6000));
    CHECK(bench.settings.set(Id::WeatherApi, "another"));
    CHECK(bench.asks(7000));
    bench.take(7000, kGood);
    bench.settings.set<Id::LocationLng>(19.0F);
    CHECK(bench.asks(8000));
    bench.take(8000, kGood);
    choose(bench.settings, OutsideSource::OpenWeatherMap);
    CHECK(bench.asks(9000));
    bench.take(9000, kGood);
    choose(bench.settings, OutsideSource::Boiler);
    CHECK_FALSE(bench.asks(10'000));
    CHECK_FALSE(bench.asks(2'000'000));
    choose(bench.settings, OutsideSource::OpenWeatherMap);
    CHECK(bench.asks(2'001'000));
}

TEST_CASE("weather client: an answer to an outdated request goes nowhere, and the new one follows at once") {
    Bench bench;
    CHECK(bench.asks(5000));
    choose(bench.settings, OutsideSource::OpenWeatherMap);
    CHECK_FALSE(bench.asks(6000));
    bench.take(7000, kGood);
    bench.sensors.weather_api().update(7000);
    bench.sensors.open_weather_map().update(7000);
    CHECK_FALSE(bench.weather_api().valid);
    CHECK_FALSE(bench.sensors.open_weather_map().value(false).valid);
    CHECK(bench.asks(7000));
    bench.take(7500, kGood);
    CHECK(bench.sensors.open_weather_map().value(false).valid);
    CHECK_FALSE(bench.weather_api().valid);

    CHECK(bench.asks(607'500));
    choose(bench.settings, OutsideSource::WeatherApi);  // there and back while it runs: dropped all the same
    CHECK_FALSE(bench.asks(608'000));
    choose(bench.settings, OutsideSource::OpenWeatherMap);
    CHECK_FALSE(bench.asks(609'000));
    bench.take(609'000, {.temperatures = Temperatures{.measured_c = 30.0F, .feels_like_c = 30.0F}});
    CHECK(bench.sensors.open_weather_map().value(false).value_c == 7.0F);
    CHECK(bench.asks(609'000));

    choose(bench.settings, OutsideSource::Pushed);
    CHECK_FALSE(bench.asks(610'000));
    bench.take(611'000, kGood);
    CHECK_FALSE(bench.asks(611'000));
}

TEST_CASE("weather client: each value goes to its place, and an end without a request is ignored") {
    Bench bench;
    bench.take(5000, kGood);
    CHECK_FALSE(bench.weather_api().valid);
    CHECK(bench.asks(5000));
    bench.take(5000, kGood);
    CHECK(bench.weather_api().value_c == 7.0F);
    CHECK(bench.sensors.weather_api().value(true).value_c == 3.0F);
    bench.take(6000, {.temperatures = Temperatures{.measured_c = 30.0F, .feels_like_c = 30.0F}});
    CHECK(bench.weather_api().value_c == 7.0F);
    CHECK(bench.asks(605'000));  // the second end has not started another pause
    bench.take(605'000, kBad);
    CHECK(bench.weather_api().value_c == 7.0F);
}

TEST_CASE("weather client: across the wrap of the counter") {
    const std::uint32_t start_ms = std::uint32_t{0} - 100'000;
    Bench good;
    CHECK(good.run(start_ms, 1'900'000, kGood) == std::vector<std::uint32_t>{0, 601'000, 1'202'000, 1'803'000});
    Bench bad;
    CHECK(bad.run(start_ms, 400'000, kBad)[43] == 355'000);

    Bench offline;  // for longer than the counter counts
    CHECK(offline.asks(5000));
    offline.take(5000, kBad);
    offline.online = false;
    for (int i = 1; i <= 100; ++i) {
        CHECK_FALSE(offline.asks(5000 + (static_cast<std::uint32_t>(i) * 42'949'673)));  // 49.7 days, back at 5 s
    }
    offline.online = true;
    CHECK(offline.asks(5100));
    offline.take(5100, kBad);
    CHECK_FALSE(offline.asks(65'099));  // no longer the first 5 minutes
    CHECK(offline.asks(65'100));
}

}  // namespace
}  // namespace ot3::weather
