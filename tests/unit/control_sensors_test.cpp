#include <doctest/doctest.h>

#include <initializer_list>
#include <limits>
#include <utility>

#include "control_rig.h"
#include "original_behaviour.h"
#include "ot3/builtin_sensor.h"
#include "ot3/external_sensor.h"
#include "ot3/pushed_temperature.h"
#include "ot3/sensor_rules.h"

namespace {

using namespace ot3::control;
using ot3::Deviations;
using ot3::test::as_the_original;
using ot3::test::FakeBuiltin;
using ot3::test::only;

constexpr float kNan = std::numeric_limits<float>::quiet_NaN();
constexpr std::uint32_t kDayMs = 86'400'000;

TEST_CASE("offsets: 0.05 K a step, at most 6.3 K") {
    CHECK(offset_from_steps(0) == 0.0F);
    CHECK(offset_from_steps(-2) == -0.1F);
    CHECK(offset_from_steps(126).has_value());
    CHECK_FALSE(offset_from_steps(127).has_value());
    CHECK_FALSE(offset_from_steps(-128).has_value());
}

TEST_CASE("freshness: limit, first value, and no return after the wrap") {
    Freshness freshness(100);
    freshness.update(1000);
    CHECK_FALSE(freshness.fresh());
    freshness.update(1099);
    CHECK_FALSE(freshness.expired());
    freshness.update(1100);
    CHECK(freshness.expired());
    freshness.value_arrived(1200);
    CHECK(freshness.fresh());
    freshness.update(1300);
    CHECK(freshness.fresh());
    freshness.update(1301);
    CHECK(freshness.expired());
    freshness.update(1200);  // 49.7 days later
    CHECK(freshness.expired());
}

TEST_CASE("freshness: choosing the source gives time for a new value, but keeps a young one") {
    Freshness freshness(100);
    freshness.value_arrived(1000);
    freshness.source_chosen();
    CHECK(freshness.fresh());
    freshness.update(1101);
    CHECK(freshness.expired());
    freshness.source_chosen();
    freshness.update(2000);
    CHECK_FALSE(freshness.expired());
    freshness.update(2100);
    CHECK(freshness.expired());
}

struct BuiltinRig {
    explicit BuiltinRig(const Deviations& deviations, std::uint32_t start_ms = 1000)
        : now_ms(start_ms), sensor(deviations) {}
    void pass(std::uint32_t step_ms) {
        now_ms += step_ms;
        sensor.update(now_ms);
        sensor.poll(now_ms, port);
    }
    void run(std::uint32_t duration_ms) {
        for (std::uint32_t done_ms = 0; done_ms < duration_ms; done_ms += 1000) {
            pass(1000);
        }
    }
    std::uint32_t now_ms;
    FakeBuiltin port;
    BuiltinSensor sensor;
};

TEST_CASE("built-in sensor: a measurement is started and read one poll later") {
    BuiltinRig rig(Deviations{});
    rig.pass(0);
    CHECK(rig.port.starts == 1);
    rig.pass(5000);
    CHECK(rig.port.reads == 0);
    rig.pass(1);
    CHECK(rig.port.reads == 1);
    CHECK(rig.sensor.reading().good);
    CHECK(rig.sensor.reading().value_c == doctest::Approx(20.0).epsilon(0.0001));
}

TEST_CASE("built-in sensor: busy and a late connection are tried again, a failed start is not noticed") {
    BuiltinRig rig(Deviations{});
    rig.port.connected = false;
    rig.run(12'000);
    CHECK(rig.port.starts == 0);
    rig.port.connected = true;
    rig.port.start_fails = true;
    rig.port.busy = true;
    rig.run(12'000);
    CHECK(rig.port.starts == 1);
    CHECK(rig.port.reads >= 1);
    rig.port.start_fails = false;
    rig.run(18'000);
    CHECK(rig.port.reads >= 2);
    CHECK_FALSE(rig.sensor.reading().good);
    rig.port.busy = false;
    rig.run(6000);
    CHECK(rig.sensor.reading().good);
}

TEST_CASE("built-in sensor: values outside -40..125 are dropped, the offset is added") {
    BuiltinRig rig(Deviations{});
    rig.sensor.set_offset(0.5F);
    rig.run(12'000);
    CHECK(rig.sensor.reading().value_c == doctest::Approx(20.5).epsilon(0.0001));
    for (const double odd_c : {-40.1, 125.1}) {
        rig.port.temperature_c = odd_c;
        rig.run(12'000);
        CHECK(rig.sensor.reading().value_c == doctest::Approx(20.5).epsilon(0.0001));
    }
    rig.port.temperature_c = 0.0;  // a real one counts, as in the original (K08)
    rig.run(12'000);
    CHECK(rig.sensor.reading().value_c == doctest::Approx(0.5).epsilon(0.0001));
}

TEST_CASE("B03: the built-in sensor is good only after a real reading") {
    BuiltinRig original(as_the_original());
    original.pass(0);
    CHECK(original.sensor.reading().good);
    CHECK(original.sensor.reading().value_c == 0.0F);
    BuiltinRig fixed(only(&Deviations::builtin_needs_reading));
    fixed.pass(0);
    CHECK_FALSE(fixed.sensor.reading().ready);
    fixed.pass(5001);
    CHECK(fixed.sensor.reading().good);
}

TEST_CASE("B04: a built-in sensor that is silent for longer than its limit has failed") {
    BuiltinRig original(as_the_original());
    BuiltinRig fixed(only(&Deviations::silent_sensor_fails));
    for (BuiltinRig* rig : {&original, &fixed}) {
        rig->run(7000);  // contact in the first pass, a reading in the last one
        REQUIRE(rig->port.reads == 1);
        rig->port.connected = false;
        rig->pass(fallback::kWiredSensorLimitMs);
        CHECK(rig->sensor.reading().good);
        rig->pass(1);
    }
    CHECK(original.sensor.reading().good);
    CHECK(fixed.sensor.reading().ready);
    CHECK_FALSE(fixed.sensor.reading().good);
    fixed.port.connected = true;
    fixed.run(12'000);
    CHECK(fixed.sensor.reading().good);
}

TEST_CASE("B04: a built-in sensor chosen again gets its time, without the old value") {
    BuiltinRig rig(Deviations{});
    rig.run(12'000);
    rig.sensor.chosen();
    CHECK(rig.sensor.reading().good);                 // still young
    rig.now_ms += 2 * fallback::kWiredSensorLimitMs;  // another source, so nobody polls
    rig.sensor.update(rig.now_ms);
    rig.sensor.chosen();
    rig.port.connected = false;
    rig.pass(0);
    CHECK_FALSE(rig.sensor.reading().ready);
    rig.pass(fallback::kWiredSensorLimitMs);
    CHECK(rig.sensor.reading().ready);
    CHECK_FALSE(rig.sensor.reading().good);
}

TEST_CASE("B05: the wrap of the counter does not stop the polls") {
    // The poll before is at -5500 ms, due at -500, and the next pass comes only after the wrap.
    for (const bool repaired : {false, true}) {
        BuiltinRig rig(repaired ? only(&Deviations::builtin_poll_by_elapsed_time) : as_the_original(),
                       std::uint32_t{0} - 5500);
        rig.pass(0);
        rig.pass(6000);
        CHECK(rig.port.reads == (repaired ? 1 : 0));
        rig.run(60'000);
        CHECK((rig.port.reads > 1) == repaired);
    }
}

TEST_CASE("B05: a sensor that was not in use for 25 days is polled at once") {
    BuiltinRig rig(Deviations{});
    rig.run(12'000);
    const int polls = rig.port.starts + rig.port.reads;
    rig.pass(25 * kDayMs);
    CHECK(rig.port.starts + rig.port.reads == polls + 1);
}

TEST_CASE("external sensor: range, offset, failure at once and recovery") {
    ExternalSensor sensor(Deviations{});
    CHECK_FALSE(sensor.reading().ready);
    sensor.set_offset(0.5F);
    sensor.report(1000, 20.0F);
    CHECK(sensor.reading().good);
    CHECK(sensor.reading().value_c == 20.5F);
    for (const float odd_c : {-127.0F, 125.5F, kNan}) {
        sensor.report(2000, 20.0F);
        sensor.report(3000, odd_c);
        CHECK(sensor.reading().ready);
        CHECK_FALSE(sensor.reading().good);
        CHECK(sensor.reading().value_c == 20.5F);
        sensor.report(4000, 28.0F);  // the next plausible one ends it, without a jump check
        CHECK(sensor.reading().good);
        sensor.report(5000, -127.0F);  // so that 20 degrees are no jump
    }
}

TEST_CASE("B04: an external sensor that is silent for longer than its limit has failed") {
    ExternalSensor original(as_the_original());
    ExternalSensor fixed(only(&Deviations::silent_sensor_fails));
    for (ExternalSensor* sensor : {&original, &fixed}) {
        sensor->report(1000, 20.0F);
        sensor->update(1000 + fallback::kWiredSensorLimitMs);
        CHECK(sensor->reading().good);
        sensor->update(1001 + fallback::kWiredSensorLimitMs);
        CHECK(sensor->reading().ready);
    }
    CHECK(original.reading().good);
    CHECK_FALSE(fixed.reading().good);
    fixed.chosen();
    CHECK_FALSE(fixed.reading().ready);
    fixed.update(2 * fallback::kWiredSensorLimitMs);
    fixed.update(3 * fallback::kWiredSensorLimitMs);
    CHECK(fixed.reading().ready);
}

TEST_CASE("B63: 85.0 counts as no report, unless it was nearly as warm before") {
    ExternalSensor original(as_the_original());
    original.report(1000, 85.0F);
    CHECK(original.reading().good);
    ExternalSensor fixed(only(&Deviations::power_on_value_dropped));
    fixed.report(1000, 85.0F);
    CHECK_FALSE(fixed.reading().ready);
    fixed.report(1000, 79.9F);
    fixed.report(2000, 85.0F);
    CHECK(fixed.reading().value_c == 79.9F);
    fixed.report(3000, 80.0F);
    fixed.report(4000, 85.0F);
    CHECK(fixed.reading().value_c == 85.0F);
}

TEST_CASE("B63: 85.0 means what the sensor sent, without the offset") {
    ExternalSensor sensor(Deviations{});
    sensor.set_offset(2.0F);
    sensor.set_fault_rules({.largest_change_k = 0.0F, .tolerated_count = 0});
    sensor.report(1000, 79.0F);  // 81 with the offset, still not near 85
    sensor.report(2000, 85.0F);
    CHECK(sensor.reading().value_c == 81.0F);
    sensor.report(3000, 83.0F);  // 85 with the offset, but a real report
    CHECK(sensor.reading().value_c == 85.0F);
    sensor.report(4000, 85.0F);
    CHECK(sensor.reading().value_c == 87.0F);
}

constexpr float kFailed = -999.0F;

/// Reports one second apart; the value in use after each, or kFailed.
void check_reports(const FaultRules& rules, std::initializer_list<std::pair<float, float>> reports) {
    ExternalSensor sensor(Deviations{});
    sensor.set_fault_rules(rules);
    std::uint32_t now_ms = 1000;
    for (const auto& [report_c, expected_c] : reports) {
        CAPTURE(now_ms);
        sensor.update(now_ms);
        sensor.report(now_ms, report_c);
        const SensorReading reading = sensor.reading();
        CHECK(reading.ready);
        CHECK((reading.good ? reading.value_c : kFailed) == expected_c);
        now_ms += 1000;
    }
}

TEST_CASE("B48: a report is compared with the one before it, accepted or not") {
    constexpr FaultRules kDefault{.largest_change_k = 1.5F, .tolerated_count = 3};
    check_reports(kDefault, {{20.0F, 20.0F}, {22.0F, 20.0F}, {22.0F, 22.0F}});
    check_reports(kDefault, {{20.0F, 20.0F}, {30.0F, 20.0F}, {20.0F, 20.0F}, {20.0F, 20.0F}});
    check_reports(kDefault,
                  {{20.0F, 20.0F}, {22.0F, 20.0F}, {24.0F, 20.0F}, {26.0F, 20.0F}, {28.0F, kFailed}, {28.0F, 28.0F}});
    check_reports({.largest_change_k = 1.5F, .tolerated_count = 0}, {{20.0F, 20.0F}, {22.0F, kFailed}, {22.0F, 22.0F}});
}

TEST_CASE("B48: exactly the threshold is good, 0 is no check, a good report ends the count") {
    check_reports({.largest_change_k = 1.5F, .tolerated_count = 0}, {{20.0F, 20.0F}, {21.5F, 21.5F}, {20.0F, 20.0F}});
    check_reports({.largest_change_k = 0.0F, .tolerated_count = 0}, {{20.0F, 20.0F}, {60.0F, 60.0F}});
    check_reports({.largest_change_k = 1.5F, .tolerated_count = 1}, {{20.0F, 20.0F},
                                                                     {30.0F, 20.0F},
                                                                     {30.0F, 30.0F},
                                                                     {20.0F, 30.0F},
                                                                     {20.0F, 20.0F},
                                                                     {30.0F, 20.0F},
                                                                     {40.0F, kFailed},
                                                                     {50.0F, kFailed}});
}

TEST_CASE("B48: no reference after a report that was not plausible, and 85.0 is none") {
    constexpr FaultRules kStrict{.largest_change_k = 1.5F, .tolerated_count = 0};
    check_reports(kStrict, {{20.0F, 20.0F}, {-127.0F, kFailed}, {28.0F, 28.0F}});
    check_reports(kStrict, {{20.0F, 20.0F}, {85.0F, 20.0F}, {21.0F, 21.0F}});
    check_reports(kStrict, {{20.0F, 20.0F}, {30.0F, kFailed}, {-127.0F, kFailed}, {20.0F, 20.0F}});
}

TEST_CASE("B48: no reference after two minutes of silence, but a jump is a sign of life") {
    ExternalSensor sensor(Deviations{});
    sensor.set_fault_rules({.largest_change_k = 1.5F, .tolerated_count = 3});
    sensor.report(1000, 20.0F);
    sensor.report(100'000, 30.0F);
    sensor.update(220'000);
    CHECK(sensor.reading().good);
    CHECK(sensor.reading().value_c == 20.0F);
    sensor.update(220'001);
    CHECK_FALSE(sensor.reading().good);
    sensor.report(220'001, 14.0F);
    CHECK(sensor.reading().good);
    CHECK(sensor.reading().value_c == 14.0F);
}

TEST_CASE("B48: the offset does not count as a jump") {
    ExternalSensor sensor(Deviations{});
    sensor.set_offset(2.0F);
    sensor.set_fault_rules({.largest_change_k = 1.5F, .tolerated_count = 0});
    for (const float report_c : {20.0F, 20.0F, 20.5F}) {
        sensor.report(1000, report_c);
        CHECK(sensor.reading().good);
        CHECK(sensor.reading().value_c == report_c + 2.0F);
    }
}

TEST_CASE("B48 alone: the check needs no other fix") {
    ExternalSensor sensor(only(&Deviations::fault_settings_work));
    sensor.set_fault_rules({.largest_change_k = 1.5F, .tolerated_count = 1});
    sensor.report(1000, 20.0F);
    sensor.report(2000, 22.0F);
    CHECK(sensor.reading().good);
    CHECK(sensor.reading().value_c == 20.0F);
    sensor.report(3000, 24.0F);
    CHECK_FALSE(sensor.reading().good);
    sensor.report(4000, 24.0F);
    CHECK(sensor.reading().value_c == 24.0F);
    sensor.update(124'001);
    sensor.report(124'001, 30.0F);  // no reference after the silence
    CHECK(sensor.reading().good);
    CHECK(sensor.reading().value_c == 30.0F);
}

TEST_CASE("B48: the original has no check, whatever the settings say") {
    ExternalSensor original(as_the_original());
    original.set_fault_rules({.largest_change_k = 1.5F, .tolerated_count = 0});
    original.report(1000, 20.0F);
    original.report(2000, 30.0F);
    CHECK(original.reading().good);
    CHECK(original.reading().value_c == 30.0F);
}

}  // namespace
