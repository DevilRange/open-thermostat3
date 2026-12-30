// Connected mode: the value, when each read and step is due, and the guard over the driver.
#include "ot3/sensors_ble_connection.h"

#include <doctest/doctest.h>

#include <array>
#include <limits>

namespace ot3::sensors {
namespace {

using Action = ReadGuard::Action;

constexpr std::uint32_t kCounterMax = std::numeric_limits<std::uint32_t>::max();
constexpr std::uint32_t kHalfCounter = 1U << 31U;  // 24.9 days

ReadSchedule switched_on(bool unplanned_read_is_due = true) {
    ReadSchedule schedule(unplanned_read_is_due);
    schedule.switch_on();
    return schedule;
}

TEST_CASE("BLE connection: battery percent") {
    CHECK(battery_percent(0) == 0);
    CHECK(battery_percent(2200) == 0);
    CHECK(battery_percent(2208) == 0);
    CHECK(battery_percent(2209) == 1);
    CHECK(battery_percent(3099) == 99);
    CHECK(battery_percent(3100) == 100);
    CHECK(battery_percent(65'535) == 100);
}

TEST_CASE("BLE connection: value") {
    const std::array<std::uint8_t, 6> bytes = {0x59, 0x08, 0x2D, 0xAB, 0x0B, 0x77};
    const std::span<const std::uint8_t> all(bytes);
    for (std::size_t size = 0; size < 5; ++size) {
        CHECK_FALSE(decode_connected_value(all.first(size)).has_value());
    }
    for (std::size_t size = 5; size <= bytes.size(); ++size) {
        const std::optional<ThermometerValues> values = decode_connected_value(all.first(size));
        REQUIRE(values.has_value());
        CHECK(values->temperature_c == 2137.0F * 0.01F);
        CHECK(values->temperature_c != 21.37F);  // the custom format gives this one
        CHECK(values->humidity_percent == 45);
        CHECK(values->battery_mv == 2987);
        CHECK(values->battery_percent == 87);
    }
}

TEST_CASE("BLE schedule: reads go on without being asked again") {
    ReadSchedule schedule(true);
    CHECK_FALSE(schedule.is_due(1000));
    schedule.switch_on();
    CHECK(schedule.is_due(1000));
    schedule.start(1000);
    CHECK(schedule.number() == 1);
    CHECK_FALSE(schedule.is_due(1000));  // under way
    schedule.succeed(2000);
    CHECK(schedule.step() == ReadStep::None);
    schedule.update(122'499);
    CHECK_FALSE(schedule.is_due(122'499));
    CHECK(schedule.is_due(122'500));  // 0.5 s to close the connection, then 120 s
    schedule.start(122'500);
    CHECK(schedule.number() == 2);
    schedule.fail(123'000, 5000);
    CHECK_FALSE(schedule.is_due(127'999));
    CHECK(schedule.is_due(128'000));
    schedule.switch_off();
    CHECK_FALSE(schedule.is_due(128'000));
}

TEST_CASE("BLE schedule: time of each step") {
    ReadSchedule schedule = switched_on();
    CHECK_FALSE(schedule.has_timed_out(kCounterMax));
    schedule.start(1000);
    CHECK(schedule.step() == ReadStep::Connect);
    CHECK_FALSE(schedule.has_timed_out(12'999));
    CHECK(schedule.has_timed_out(13'000));
    std::uint32_t now_ms = 5000;
    for (const ReadStep step : {ReadStep::FindService, ReadStep::FindCharacteristic, ReadStep::ReadValue}) {
        schedule.next_step(now_ms);
        CHECK(schedule.step() == step);
        CHECK_FALSE(schedule.has_timed_out(now_ms + 4999));
        CHECK(schedule.has_timed_out(now_ms + 5000));
        now_ms += 1000;
    }
    schedule.next_step(now_ms + 3000);  // there is none after the last: its time goes on
    CHECK(schedule.step() == ReadStep::ReadValue);
    CHECK(schedule.has_timed_out(now_ms + 4000));
    schedule.fail(now_ms, 0);
    CHECK(schedule.step() == ReadStep::None);
    CHECK_FALSE(schedule.has_timed_out(now_ms + 5000));
    schedule.next_step(now_ms);
    CHECK(schedule.step() == ReadStep::None);
}

TEST_CASE("BLE schedule: handles are kept from a success to the next failure") {
    ReadSchedule schedule = switched_on();
    schedule.start(1000);
    schedule.succeed(1000);
    for (int i = 0; i < 2; ++i) {
        schedule.start(200'000);
        schedule.next_step(200'000);
        CHECK(schedule.step() == ReadStep::ReadValue);
        schedule.succeed(200'000);
    }
    schedule.start(400'000);
    schedule.fail(400'000, 0);
    schedule.start(400'000);
    schedule.next_step(400'000);
    CHECK(schedule.step() == ReadStep::FindService);
}

TEST_CASE("BLE schedule: a read that is cut has to end before the next one") {
    ReadSchedule schedule = switched_on();
    schedule.switch_off();
    CHECK_FALSE(schedule.is_cut());  // there was none
    schedule.switch_on();
    schedule.start(1000);
    CHECK_FALSE(schedule.is_cut());
    schedule.switch_off();
    CHECK(schedule.is_cut());
    CHECK(schedule.has_timed_out(13'000));
    schedule.switch_on();
    CHECK(schedule.is_cut());
    CHECK_FALSE(schedule.is_due(1000));
    schedule.fail(1000, 0);
    CHECK_FALSE(schedule.is_cut());
    CHECK(schedule.is_due(1000));
}

TEST_CASE("BLE schedule: handles are forgotten for another thermometer") {
    ReadSchedule schedule = switched_on();
    schedule.start(1000);
    schedule.succeed(1000);
    schedule.switch_off();
    schedule.switch_on();
    schedule.start(200'000);
    schedule.next_step(200'000);
    CHECK(schedule.step() == ReadStep::ReadValue);
    schedule.succeed(200'000);
    schedule.forget_handles();
    schedule.start(400'000);
    schedule.next_step(400'000);
    CHECK(schedule.step() == ReadStep::FindService);
}

TEST_CASE("BLE schedule: the stack is off from a success to the next read") {
    ReadSchedule schedule = switched_on();
    CHECK_FALSE(schedule.is_resting(1000));
    schedule.start(1000);
    CHECK_FALSE(schedule.is_resting(1000));
    schedule.succeed(2000);
    CHECK(schedule.is_resting(2000));
    CHECK(schedule.is_resting(122'499));
    CHECK_FALSE(schedule.is_resting(122'500));
    schedule.start(122'500);
    schedule.fail(122'500, 5000);
    CHECK_FALSE(schedule.is_resting(122'500));
    schedule.start(130'000);
    schedule.succeed(130'000);
    schedule.switch_off();
    CHECK_FALSE(schedule.is_resting(130'000));
    schedule.switch_on();
    CHECK_FALSE(schedule.is_resting(130'000));
    schedule.start(130'000);
    schedule.switch_off();
    schedule.succeed(130'000);
    CHECK_FALSE(schedule.is_resting(130'000));
}

TEST_CASE("BLE schedule: across the wrap of the counter") {
    ReadSchedule schedule = switched_on();
    schedule.start(kCounterMax - 999);
    CHECK_FALSE(schedule.has_timed_out(10'999));
    CHECK(schedule.has_timed_out(11'000));
    schedule.fail(kCounterMax - 999, 2000);
    schedule.update(kCounterMax);
    CHECK_FALSE(schedule.is_due(999));
    CHECK(schedule.is_due(1000));
}

TEST_CASE("B119: the first read is due at once, however long after the start") {
    for (const std::uint32_t now_ms : {std::uint32_t{0}, kHalfCounter - 1}) {
        CHECK(switched_on(false).is_due(now_ms));
        CHECK(switched_on(true).is_due(now_ms));
    }
    for (const std::uint32_t now_ms : {kHalfCounter + 1, 30U * 86'400'000U}) {
        CHECK_FALSE(switched_on(false).is_due(now_ms));
        CHECK(switched_on(true).is_due(now_ms));
    }
}

TEST_CASE("B119: a read is due at once if the last plan is long past, and a plan that still holds is kept") {
    for (const bool repaired : {false, true}) {
        ReadSchedule schedule = switched_on(repaired);
        schedule.start(1000);
        schedule.succeed(1000);
        schedule.switch_off();
        schedule.update(60'000);
        schedule.switch_on();
        CHECK_FALSE(schedule.is_due(121'499));
        CHECK(schedule.is_due(121'500));
        schedule.switch_off();
        schedule.update(121'500);  // passes go on while another source is chosen
        schedule.switch_on();
        CHECK(schedule.is_due(121'500 + kHalfCounter - 1));
        CHECK(schedule.is_due(121'500 + kHalfCounter + 1) == repaired);
        schedule.update(121'500 + kHalfCounter + 1);
        CHECK(schedule.is_due(121'500 + kHalfCounter + 1) == repaired);
    }
}

TEST_CASE("BLE guard: quiet as long as reads end") {
    ReadGuard guard;
    CHECK(guard.check(kCounterMax, true) == Action::None);
    guard.read_started(1000);
    CHECK(guard.check(68'999, true) == Action::None);
    guard.read_ended();
    CHECK(guard.check(69'000, true) == Action::None);
}

TEST_CASE("BLE guard: stack after 68 s, unit after another 68 s in connected mode") {
    ReadGuard guard;
    guard.read_started(1000);
    CHECK(guard.check(69'000, true) == Action::RestartStack);
    CHECK(guard.check(69'000, true) == Action::None);
    CHECK(guard.check(136'999, true) == Action::None);
    CHECK(guard.check(137'000, false) == Action::None);  // no packet since the restart of the stack
    CHECK(guard.check(300'000, true) == Action::RestartUnit);
    guard.read_ended();
    CHECK(guard.check(300'000, true) == Action::None);
}

TEST_CASE("BLE guard: a read that ends after the restart of the stack is forgiven") {
    ReadGuard guard;
    guard.read_started(kCounterMax - 999);
    CHECK(guard.check(66'999, true) == Action::None);
    CHECK(guard.check(67'000, true) == Action::RestartStack);
    guard.read_ended();
    CHECK(guard.check(200'000, true) == Action::None);
    guard.read_started(200'000);
    CHECK(guard.check(267'999, true) == Action::None);
    CHECK(guard.check(268'000, true) == Action::RestartStack);
}

}  // namespace
}  // namespace ot3::sensors
