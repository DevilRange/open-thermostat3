#include <doctest/doctest.h>

#include <cmath>
#include <limits>

#include "original_behaviour.h"
#include "ot3/fallback_limits.h"
#include "ot3/outside_temperature.h"
#include "ot3/pushed_temperature.h"

namespace {

using namespace ot3::control;
using ot3::Deviations;
using ot3::test::as_the_original;
using ot3::test::only;

constexpr float kNan = std::numeric_limits<float>::quiet_NaN();

PushedTemperature enabled(const Deviations& deviations) {
    PushedTemperature pushed(deviations);
    pushed.enable(true);
    pushed.update(5000);
    return pushed;
}

TEST_CASE("pushed value: only while the source is selected, and only numbers") {
    PushedTemperature pushed(Deviations{});
    CHECK(pushed.push(6000, 20.0F) == PushResult::OtherSource);
    CHECK(pushed.push(6000, 85.1F) == PushResult::OutOfRange);  // wrong for every source (B157)
    pushed.enable(true);
    CHECK(pushed.push(6000, kNan) == PushResult::OutOfRange);
    CHECK_FALSE(pushed.reading(6000).ready);
    CHECK(pushed.push(6000, 20.0F) == PushResult::Taken);
    CHECK(pushed.reading(6000).good);
    PushedTemperature original = enabled(as_the_original());
    CHECK(original.push(6000, kNan) == PushResult::OutOfRange);
}

TEST_CASE("pushed values outside -40..85 are ignored and are no sign of life") {
    PushedTemperature original = enabled(as_the_original());
    CHECK(original.push(6000, 3.4e38F) == PushResult::Taken);
    PushedTemperature fixed = enabled(only(&Deviations::pushed_range_checked));
    CHECK(fixed.push(6000, 20.0F) == PushResult::Taken);
    for (const float odd_c : {-40.1F, 85.1F, 3.4e38F, -std::numeric_limits<float>::infinity()}) {
        CHECK(fixed.push(100'000, odd_c) == PushResult::OutOfRange);
    }
    CHECK_FALSE(fixed.reading(130'000).good);
    CHECK(fixed.push(130'000, 15.0F) == PushResult::Taken);  // the odd values did not count as a first jump either
    CHECK(fixed.push(130'000, 21.0F) == PushResult::Taken);
}

TEST_CASE("exactly -40 and 85 are still inside the range") {
    for (const float limit_c : {-40.0F, 85.0F}) {
        PushedTemperature pushed = enabled(Deviations{});
        CHECK(pushed.push(6000, limit_c) == PushResult::Taken);
        CHECK(pushed.reading(6000).good);
        CHECK(pushed.reading(6000).value_c == limit_c);
    }
    PushedTemperature pushed = enabled(Deviations{});
    CHECK(pushed.push(6000, std::nextafter(-40.0F, -41.0F)) == PushResult::OutOfRange);
    CHECK(pushed.push(6000, std::nextafter(85.0F, 86.0F)) == PushResult::OutOfRange);
}

TEST_CASE("B62: a jump is dropped once, 50 percent in the original, 10 K now") {
    PushedTemperature original = enabled(as_the_original());
    CHECK(original.push(6000, 10.0F) == PushResult::Taken);
    CHECK(original.push(7000, 16.0F) == PushResult::Jump);
    CHECK(original.push(8000, 16.0F) == PushResult::Taken);
    CHECK(original.push(9000, 0.5F) == PushResult::Jump);
    CHECK(original.push(9000, 0.5F) == PushResult::Taken);
    CHECK(original.push(9500, 30.0F) == PushResult::Taken);  // below 1 degree there is no check
    CHECK(original.push(9600, 44.0F) == PushResult::Taken);

    PushedTemperature fixed = enabled(only(&Deviations::pushed_jump_in_kelvin));
    CHECK(fixed.push(6000, 10.0F) == PushResult::Taken);
    CHECK(fixed.push(7000, 16.0F) == PushResult::Taken);
    CHECK(fixed.push(8000, 26.0F) == PushResult::Taken);  // exactly 10 K
    CHECK(fixed.push(9000, 5.0F) == PushResult::Jump);
    CHECK(fixed.push(10'000, 5.0F) == PushResult::Taken);  // the second in a row is believed
    CHECK(fixed.push(11'000, -5.0F) == PushResult::Taken);
    CHECK(fixed.push(12'000, 5.5F) == PushResult::Jump);
}

TEST_CASE("B62: a dropped jump renews a value that is still valid, but revives no expired one") {
    PushedTemperature original = enabled(as_the_original());
    CHECK(original.push(10'000, 20.0F) == PushResult::Taken);
    CHECK(original.push(100'000, 40.0F) == PushResult::Jump);
    CHECK_FALSE(original.reading(130'001).good);

    PushedTemperature fixed = enabled(Deviations{});
    CHECK(fixed.push(10'000, 20.0F) == PushResult::Taken);
    CHECK(fixed.push(910'000, 40.0F) == PushResult::Jump);  // the sender has a cycle of 15 min
    fixed.update(1'870'000);
    CHECK(fixed.reading(1'870'000).good);
    CHECK(fixed.reading(1'870'000).value_c == 20.0F);
    fixed.update(1'870'001);
    CHECK_FALSE(fixed.reading(1'870'001).good);

    PushedTemperature expired = enabled(Deviations{});
    CHECK(expired.push(10'000, 20.0F) == PushResult::Taken);
    expired.update(970'001);
    CHECK(expired.push(970'002, 40.0F) == PushResult::Jump);  // also an expired value is compared
    CHECK_FALSE(expired.reading(970'002).good);
    CHECK(expired.push(970'003, 90.0F) == PushResult::OutOfRange);
    CHECK(expired.push(970'004, 40.0F) == PushResult::Taken);
    CHECK(expired.reading(970'004).good);
}

TEST_CASE("B47: a pushed value lasts 16 minutes, in the original 2") {
    PushedTemperature original = enabled(as_the_original());
    PushedTemperature fixed = enabled(only(&Deviations::pushed_lasts_longer));
    CHECK(original.push(10'000, 20.0F) == PushResult::Taken);
    CHECK(original.reading(130'000).good);
    CHECK_FALSE(original.reading(130'001).good);
    CHECK(original.reading(130'001).ready);
    CHECK(fixed.push(10'000, 20.0F) == PushResult::Taken);
    CHECK(fixed.reading(970'000).good);
    CHECK_FALSE(fixed.reading(970'001).good);
}

TEST_CASE("B64: an expired pushed value stays expired, and time 0 is a time") {
    PushedTemperature original = enabled(as_the_original());
    PushedTemperature fixed = enabled(only(&Deviations::pushed_failure_latched));
    for (PushedTemperature* pushed : {&original, &fixed}) {
        CHECK(pushed->push(10'000, 20.0F) == PushResult::Taken);
        pushed->update(200'000);
        CHECK_FALSE(pushed->reading(200'000).good);
        pushed->update(10'500);  // 49.7 days after the push
    }
    CHECK(original.reading(10'500).good);
    CHECK_FALSE(fixed.reading(10'500).good);
    CHECK(original.push(0, 20.0F) == PushResult::Taken);
    CHECK(fixed.push(0, 20.0F) == PushResult::Taken);
    CHECK_FALSE(original.reading(1).good);
    CHECK(fixed.reading(1).good);
}

TEST_CASE("B04: a pushed source chosen again waits for a new value") {
    PushedTemperature original = enabled(as_the_original());
    PushedTemperature fixed = enabled(Deviations{});
    constexpr std::uint32_t kLater = 10'000 + (2 * fallback::kPushedLimitMs);
    for (PushedTemperature* pushed : {&original, &fixed}) {
        CHECK(pushed->push(10'000, 20.0F) == PushResult::Taken);
        pushed->update(kLater);
        pushed->chosen();
        pushed->update(kLater);
    }
    CHECK(original.reading(kLater).ready);  // failed at once
    CHECK_FALSE(fixed.reading(kLater).ready);
    fixed.update(kLater + fallback::kPushedLimitMs);
    CHECK(fixed.reading(kLater + fallback::kPushedLimitMs).ready);
}

OutsideReadings some_readings() {
    return {.external = {.value_c = 1.0F, .valid = true},
            .boiler = {.value_c = 2.0F, .valid = true, .usable = true, .has_sensor = true},
            .pushed = {.value_c = 3.0F, .valid = true},
            .diyless = {.value_c = 4.0F, .valid = true},
            .weather_api = {.value_c = 5.0F, .valid = true},
            .open_weather_map = {.value_c = 6.0F, .valid = true}};
}

float outside_from(int source, const OutsideReadings& readings, const Deviations& deviations,
                   std::int8_t offset_steps = 0) {
    SensorSettings settings;
    settings.outside_source = static_cast<OutsideSource>(source);
    settings.outside_offset_steps = offset_steps;
    return select_outside(settings, readings, deviations);
}

TEST_CASE("outside temperature: every source") {
    const OutsideReadings readings = some_readings();
    for (const Deviations& deviations : {Deviations{}, as_the_original()}) {
        CHECK(outside_from(0, readings, deviations) == 1.0F);
        CHECK(outside_from(1, readings, deviations) == 2.0F);
        CHECK(outside_from(2, readings, deviations) == 3.0F);
        CHECK(outside_from(4, readings, deviations) == 5.0F);
        CHECK(outside_from(5, readings, deviations) == 6.0F);
        CHECK(outside_from(6, readings, deviations, 20) == 3.0F);
        CHECK(std::isnan(outside_from(7, readings, deviations)));
    }
    CHECK(outside_from(3, readings, as_the_original()) == 4.0F);
    CHECK(outside_from(3, readings, Deviations{}) == 2.0F);
}

TEST_CASE("B06: a value that never came or is too old is unknown") {
    OutsideReadings readings = some_readings();
    readings.external.valid = readings.pushed.valid = false;
    readings.diyless.valid = readings.weather_api.valid = readings.open_weather_map.valid = false;
    for (const int source : {0, 2, 3, 4, 5}) {
        CAPTURE(source);
        CHECK_FALSE(std::isnan(outside_from(source, readings, as_the_original())));
        CHECK(std::isnan(outside_from(source, readings, only(&Deviations::outside_expires))));
    }
}

TEST_CASE("boiler as outside source: range, and an ID the boiler does not support") {
    for (const Deviations& deviations : {Deviations{}, as_the_original()}) {
        OutsideReadings readings = some_readings();
        for (const float odd_c : {-40.0F, 50.0F, 99.0F}) {
            readings.boiler.value_c = odd_c;
            CHECK(std::isnan(outside_from(1, readings, deviations)));
        }
        readings.boiler.value_c = 5.0F;
        readings.boiler.usable = false;
        CHECK(std::isnan(outside_from(1, readings, deviations)));
    }
}

TEST_CASE("B11: 0.0 from the boiler counts once it has sent something else") {
    const Deviations fixed = only(&Deviations::boiler_zero_is_a_value);
    OutsideReadings readings = some_readings();
    readings.boiler.value_c = 0.0F;
    CHECK(std::isnan(outside_from(1, readings, as_the_original())));
    CHECK(outside_from(1, readings, fixed) == 0.0F);
    readings.boiler.has_sensor = false;
    CHECK(std::isnan(outside_from(1, readings, fixed)));
    // DATA-INVALID with an offset: the original takes the offset for a value.
    readings.boiler.has_sensor = true;
    readings.boiler.valid = false;
    CHECK(outside_from(1, readings, as_the_original(), 10) == 0.5F);
    CHECK(std::isnan(outside_from(1, readings, fixed, 10)));
}

TEST_CASE("weather report: feels like, and its time limit") {
    WeatherReport report(1000);
    CHECK_FALSE(report.value(false).valid);
    report.take(5000, 7.0F, 4.0F);
    CHECK(report.value(false).value_c == 7.0F);
    CHECK(report.value(true).value_c == 4.0F);
    report.update(6000);
    CHECK(report.value(false).valid);
    report.update(6001);
    CHECK_FALSE(report.value(false).valid);
}

using Origin = CurveOutside::Origin;

void check_curve(const OutsideBridge& bridge, Origin origin, float value_c) {
    const CurveOutside curve = bridge.curve();
    CHECK(curve.origin == origin);
    if (std::isnan(value_c)) {
        CHECK(std::isnan(curve.value_c));
    } else {
        CHECK(curve.value_c == value_c);
    }
}

struct BridgedSource {
    OutsideSource source;
    std::uint32_t first_value_ms;
};
constexpr BridgedSource kBridged[] = {{OutsideSource::External, 120'000},
                                      {OutsideSource::Pushed, 960'000},
                                      {OutsideSource::WeatherApi, 900'000},
                                      {OutsideSource::OpenWeatherMap, 900'000}};
constexpr std::uint32_t kHoldMs = 14'400'000;

Deviations without_boiler_bridge() {
    Deviations deviations;
    deviations.lost_boiler_value_bridged = false;
    return deviations;
}

TEST_CASE("curve: the last outside value for 4 hours, then 0 degrees, until a value comes") {
    for (const BridgedSource& bridged : kBridged) {
        CAPTURE(static_cast<int>(bridged.source));
        OutsideBridge bridge(Deviations{});
        bridge.update(1000, bridged.source, 7.0F);
        check_curve(bridge, Origin::Live, 7.0F);
        bridge.update(500'000, bridged.source, 6.0F);
        bridge.update(501'000, bridged.source, kNan);
        check_curve(bridge, Origin::Last, 6.0F);
        bridge.update(501'000 + kHoldMs - 1000, bridged.source, kNan);
        check_curve(bridge, Origin::Last, 6.0F);
        bridge.update(501'000 + kHoldMs, bridged.source, kNan);
        check_curve(bridge, Origin::Assumed, 0.0F);
        bridge.update(502'000, bridged.source, kNan);  // 49.7 days later
        check_curve(bridge, Origin::Assumed, 0.0F);
        bridge.update(503'000, bridged.source, -3.0F);
        check_curve(bridge, Origin::Live, -3.0F);
        bridge.update(504'000, bridged.source, kNan);  // and the 4 hours start afresh
        check_curve(bridge, Origin::Last, -3.0F);
    }
}

TEST_CASE("curve: without a value since the start it waits as long as the source may need") {
    for (const BridgedSource& bridged : kBridged) {
        CAPTURE(static_cast<int>(bridged.source));
        OutsideBridge bridge(Deviations{});
        bridge.update(1000, bridged.source, kNan);
        check_curve(bridge, Origin::None, kNan);
        bridge.update(bridged.first_value_ms, bridged.source, kNan);
        check_curve(bridge, Origin::None, kNan);
        bridge.update(1000 + bridged.first_value_ms, bridged.source, kNan);
        check_curve(bridge, Origin::Assumed, 0.0F);
        bridge.update(2000 + bridged.first_value_ms, bridged.source, 9.0F);
        check_curve(bridge, Origin::Live, 9.0F);
    }
}

TEST_CASE("curve: off at once without the boiler's value, as in the original, or with an unknown source") {
    struct Row {
        OutsideSource source;
        Deviations deviations;
    };
    for (const Row& row : {Row{OutsideSource::Boiler, without_boiler_bridge()},
                           Row{OutsideSource::BoilerDefault, without_boiler_bridge()},
                           Row{static_cast<OutsideSource>(7), Deviations{}}}) {
        const OutsideSource source = row.source;
        OutsideBridge bridge(row.deviations);
        bridge.update(1000, source, kNan);
        bridge.update(1000 + (2 * kHoldMs), source, kNan);
        check_curve(bridge, Origin::None, kNan);
        bridge.update(2000 + (2 * kHoldMs), source, 7.0F);
        check_curve(bridge, Origin::Live, 7.0F);
        bridge.update(3000 + (2 * kHoldMs), source, kNan);
        check_curve(bridge, Origin::None, kNan);
        bridge.update(3000 + (4 * kHoldMs), source, kNan);
        check_curve(bridge, Origin::None, kNan);
    }
}

TEST_CASE("curve: a change of the source while the value is missing") {
    OutsideBridge bridge(Deviations{});
    bridge.update(1000, OutsideSource::Pushed, 7.0F);
    bridge.update(2000, OutsideSource::Pushed, kNan);
    bridge.update(3000, OutsideSource::Boiler, kNan);  // ends the bridge at once
    check_curve(bridge, Origin::None, kNan);
    bridge.update(4000, OutsideSource::Diyless, kNan);  // the last value is still less than 4 hours old
    check_curve(bridge, Origin::Last, 7.0F);
    bridge.update(2000 + kHoldMs - 1, OutsideSource::External, kNan);
    check_curve(bridge, Origin::Last, 7.0F);
    bridge.update(2000 + kHoldMs, OutsideSource::External, kNan);  // counted from the loss, not from the change
    check_curve(bridge, Origin::Assumed, 0.0F);
    bridge.update(3000 + kHoldMs, OutsideSource::Pushed, kNan);
    check_curve(bridge, Origin::Assumed, 0.0F);
    bridge.update(4000 + kHoldMs, OutsideSource::BoilerDefault, kNan);
    check_curve(bridge, Origin::None, kNan);

    OutsideBridge from_boiler(Deviations{});
    from_boiler.update(1000, OutsideSource::Boiler, 4.0F);
    from_boiler.update(2000, OutsideSource::Pushed, kNan);
    check_curve(from_boiler, Origin::Last, 4.0F);
}

TEST_CASE("curve: without any value the wait starts again with a new source") {
    OutsideBridge bridge(Deviations{});
    bridge.update(1000, OutsideSource::External, kNan);
    bridge.update(121'000, OutsideSource::External, kNan);
    check_curve(bridge, Origin::Assumed, 0.0F);
    bridge.update(122'000, OutsideSource::Pushed, kNan);
    check_curve(bridge, Origin::None, kNan);
    bridge.update(1'081'999, OutsideSource::Pushed, kNan);
    check_curve(bridge, Origin::None, kNan);
    bridge.update(1'082'000, OutsideSource::Pushed, kNan);
    check_curve(bridge, Origin::Assumed, 0.0F);
}

}  // namespace
