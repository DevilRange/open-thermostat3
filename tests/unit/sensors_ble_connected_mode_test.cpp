// Connected mode of the Bluetooth thermometer: what starts and ends it, and what its reads count for.
#include <doctest/doctest.h>

#include <vector>

#include "ot3/sensors_ble_thermometer.h"
#include "sensors_ble_bench.h"

namespace ot3::sensors {
namespace {

using namespace test;
using Action = ReadGuard::Action;

TEST_CASE("BLE connected mode: one stock packet is enough for all reads") {
    BleThermometer thermometer = chosen(0);
    CHECK_FALSE(send(thermometer, 5000, stock_packet()));
    std::uint32_t now_ms = 5000;
    for (int i = 0; i < 5; ++i) {
        read_value(thermometer, now_ms);
        CHECK_FALSE(thermometer.read_is_due(now_ms + 120'499));
        now_ms += 120'500;
        thermometer.update(now_ms);
        CHECK(thermometer.is_good(now_ms));
    }
    CHECK(thermometer.statistics().received() == 5);
}

TEST_CASE("BLE connected mode: a read, step by step") {
    BleThermometer thermometer = chosen(0);
    CHECK_FALSE(send(thermometer, 5000, stock_packet()));
    thermometer.start_read(5000);
    CHECK_FALSE(thermometer.read_has_timed_out(16'999));
    CHECK(thermometer.read_has_timed_out(17'000));
    for (int step = 0; step < 3; ++step) {
        thermometer.read_step_done(6000);
    }
    CHECK(thermometer.schedule().step() == ReadStep::ReadValue);
    CHECK(thermometer.read_has_timed_out(11'000));
    CHECK(thermometer.read_finished(7000, kValue, -70));
    CHECK(thermometer.values().temperature_c == 20.0F);
    CHECK(thermometer.values().battery_percent == 88);
    CHECK(thermometer.rssi_dbm() == -70);
    CHECK(thermometer.statistics().received() == 1);
    CHECK(thermometer.is_good(247'000));
    CHECK_FALSE(thermometer.is_good(247'001));
}

TEST_CASE("BLE connected mode: reads change the average, failures count once") {
    BleThermometer thermometer = chosen(0);
    CHECK_FALSE(send(thermometer, 5000, stock_packet()));
    read_value(thermometer, 5000);
    CHECK(thermometer.statistics().average_interval_ms() == 60'000);
    read_value(thermometer, 125'560);
    CHECK(thermometer.statistics().average_interval_ms() == 75'140);
    CHECK(thermometer.statistics().received() == 2);
    thermometer.start_read(300'000);
    thermometer.read_failed(300'000);
    CHECK(thermometer.schedule().next_read_ms() == 305'000);
    read_value(thermometer, 305'000);
    CHECK(thermometer.statistics().received() == 3);
    CHECK(thermometer.statistics().lost() == 1);
}

TEST_CASE("BLE connected mode: every 256th read is not counted, but gives its value") {
    BleThermometer thermometer = chosen(0);
    CHECK_FALSE(send(thermometer, 5000, stock_packet()));
    std::uint32_t now_ms = 5000;
    for (int i = 1; i <= 257; ++i) {
        read_value(thermometer, now_ms);
        CHECK(thermometer.age_ms(now_ms) == 0);
        CHECK(thermometer.statistics().received() == static_cast<unsigned>(i < 256 ? i : i - 1));
        now_ms += 120'500;
    }
    CHECK(thermometer.statistics().lost() == 0);
}

TEST_CASE("BLE connected mode: pause after a failed read, 2 s without and 5 s with a value") {
    BleThermometer thermometer = chosen(0);
    CHECK_FALSE(send(thermometer, 5000, stock_packet()));
    thermometer.start_read(5000);
    thermometer.read_failed(6000);
    CHECK(thermometer.statistics().lost() == 1);
    CHECK_FALSE(thermometer.read_is_due(7999));
    CHECK(thermometer.read_is_due(8000));
    thermometer.start_read(8000);
    CHECK_FALSE(thermometer.read_finished(8000, std::span(kValue).first(4), -70));
    CHECK(thermometer.statistics().lost() == 2);
    CHECK(thermometer.schedule().next_read_ms() == 10'000);
    CHECK_FALSE(thermometer.is_ready());
    read_value(thermometer, 10'000);
    thermometer.start_read(130'500);
    thermometer.read_failed(131'000);
    CHECK(thermometer.schedule().next_read_ms() == 136'000);
    CHECK(thermometer.age_ms(131'000) == 121'000);
}

TEST_CASE("BLE connected mode: custom packets are taken, but do not end it") {
    BleThermometer thermometer = chosen(0);
    CHECK_FALSE(send(thermometer, 1000, stock_packet()));
    CHECK(send(thermometer, 1000, custom_packet(1)));
    CHECK(thermometer.values().temperature_c == 21.0F);
    CHECK(thermometer.read_is_due(1000));
    CHECK(thermometer.is_good(241'000));
    CHECK_FALSE(thermometer.is_good(241'001));
}

TEST_CASE("BLE connected mode: a scan of the user ends it and keeps it off, but broadcast values are taken") {
    BleThermometer thermometer = chosen(0);
    CHECK_FALSE(send(thermometer, 1000, stock_packet()));
    thermometer.start_scan();
    CHECK_FALSE(thermometer.read_is_due(1000));
    CHECK_FALSE(send(thermometer, 2000, stock_packet()));
    CHECK_FALSE(thermometer.read_is_due(2000));
    CHECK(send(thermometer, 2000, custom_packet(1)));
    CHECK(thermometer.is_good(182'000));
    CHECK_FALSE(thermometer.is_good(182'001));  // the limit of broadcast mode again
    thermometer.end_scan();
    CHECK_FALSE(thermometer.read_is_due(3000));
    CHECK_FALSE(send(thermometer, 3000, stock_packet()));
    CHECK(thermometer.read_is_due(3000));
}

TEST_CASE("BLE connected mode: ends with a new address, and with the source off or on") {
    BleThermometer thermometer = chosen(0);
    CHECK_FALSE(send(thermometer, 1000, stock_packet()));
    CHECK(thermometer.set_address(2000, "a4:c1:38:01:02:04"));
    CHECK_FALSE(thermometer.read_is_due(2000));
    CHECK(thermometer.set_address(3000, kConfigured));
    CHECK_FALSE(thermometer.read_is_due(3000));
    CHECK_FALSE(send(thermometer, 4000, stock_packet()));
    thermometer.set_enabled(5000, false);
    CHECK_FALSE(thermometer.read_is_due(5000));
    thermometer.set_enabled(6000, true);
    CHECK_FALSE(thermometer.read_is_due(6000));
}

TEST_CASE("BLE connected mode: no read follows an invalid address, but counts, mode and handles stay") {
    BleThermometer thermometer = chosen(0);
    CHECK_FALSE(send(thermometer, 5000, stock_packet()));
    read_value(thermometer, 5080);
    CHECK(thermometer.read_is_due(125'580));
    CHECK_FALSE(thermometer.set_address(6000, "null"));
    CHECK_FALSE(thermometer.is_ready());
    CHECK_FALSE(thermometer.read_is_due(125'580));
    CHECK_FALSE(thermometer.read_is_due(500'000));
    CHECK(thermometer.schedule().is_on());
    CHECK(thermometer.statistics().received() == 1);
}

TEST_CASE("BLE connected mode: a read goes on with the known handles if the address becomes invalid") {
    BleThermometer thermometer = chosen(0);
    CHECK_FALSE(send(thermometer, 1000, stock_packet()));
    read_value(thermometer, 1000);
    thermometer.start_read(121'500);
    CHECK_FALSE(thermometer.set_address(121'600, ""));
    thermometer.read_step_done(121'700);
    CHECK(thermometer.schedule().step() == ReadStep::ReadValue);
}

TEST_CASE("BLE connected mode: an invalid address drops the value of a read under way, a failure is counted") {
    for (const bool succeeds : {false, true}) {
        CAPTURE(succeeds);
        BleThermometer thermometer = chosen(0);
        CHECK_FALSE(send(thermometer, 5000, stock_packet()));
        thermometer.start_read(5000);
        thermometer.read_step_done(5010);
        CHECK_FALSE(thermometer.set_address(5050, ""));
        CHECK_FALSE(thermometer.schedule().is_cut());
        if (succeeds) {
            CHECK_FALSE(thermometer.read_finished(5080, kValue, -70));
        } else {
            thermometer.read_failed(5080);
        }
        CHECK_FALSE(thermometer.is_ready());
        CHECK(thermometer.values().battery_mv == 0);
        CHECK(thermometer.statistics().received() == 0);
        CHECK(thermometer.statistics().lost() == (succeeds ? 0 : 1));
        CHECK(thermometer.schedule().next_read_ms() == (succeeds ? 125'580 : 7580));
    }
}

TEST_CASE("BLE connected mode: a failure after connecting takes 0.5 s longer, for closing the connection") {
    BleThermometer thermometer = chosen(0);
    CHECK_FALSE(send(thermometer, 1000, stock_packet()));
    std::uint32_t now_ms = 1000;
    for (const std::uint32_t pause_ms : {2000U, 5000U}) {  // without and with a value
        for (int steps = 0; steps <= 3; ++steps) {
            CAPTURE(steps);
            thermometer.start_read(now_ms);
            for (int step = 0; step < steps; ++step) {
                thermometer.read_step_done(now_ms);
            }
            thermometer.read_failed(now_ms);
            CHECK(thermometer.schedule().next_read_ms() == now_ms + pause_ms + (steps == 0 ? 0 : 500));
            now_ms = thermometer.schedule().next_read_ms();
        }
        read_value(thermometer, now_ms);
        now_ms = thermometer.schedule().next_read_ms();
    }
}

TEST_CASE("BLE connected mode: a read that was cut fails without the 0.5 s, also if it was past connecting") {
    BleThermometer thermometer = chosen(0);
    CHECK_FALSE(send(thermometer, 1000, stock_packet()));
    thermometer.start_read(1000);
    thermometer.read_step_done(1100);
    thermometer.start_scan();
    thermometer.end_scan();
    CHECK_FALSE(send(thermometer, 1400, stock_packet()));
    CHECK(thermometer.schedule().is_cut());
    thermometer.read_failed(1500);
    CHECK(thermometer.schedule().next_read_ms() == 3500);
}

/// A thermometer that has given `values` readings over a connection, with the next read under way since 200 s.
BleThermometer being_read(int values) {
    BleThermometer thermometer = chosen(0);
    CHECK_FALSE(send(thermometer, 1000, stock_packet()));
    for (int i = 0; i < values; ++i) {
        read_value(thermometer, 50'000);
    }
    thermometer.start_read(200'000);
    CHECK_FALSE(thermometer.schedule().is_cut());
    return thermometer;
}

TEST_CASE("BLE connected mode: another address cuts a read, whose failure counts for the new one") {
    BleThermometer thermometer = being_read(1);
    CHECK(thermometer.set_address(201'000, "a4:c1:38:01:02:04"));
    CHECK(thermometer.schedule().is_cut());
    thermometer.read_failed(202'000);
    CHECK(thermometer.statistics().received() == 0);
    CHECK(thermometer.statistics().lost() == 1);
    CHECK(LossText(thermometer.statistics()).text() == "--");
    CHECK(thermometer.schedule().next_read_ms() == 204'000);
    const BleAddress sender = {{0xA4, 0xC1, 0x38, 0x01, 0x02, 0x04}};
    const std::vector<std::uint8_t> packet = custom_packet(2);  // the number of the read that was cut
    CHECK(thermometer.receive(205'000, {.sender = sender, .data = packet}));
    CHECK(thermometer.statistics().received() == 0);
}

TEST_CASE("BLE connected mode: after a cut read the first packet of the new address is counted by its difference") {
    BleThermometer thermometer = being_read(0);  // the read has the number 1
    CHECK(thermometer.set_address(201'000, "a4:c1:38:01:02:04"));
    thermometer.read_failed(202'000);
    const BleAddress sender = {{0xA4, 0xC1, 0x38, 0x01, 0x02, 0x04}};
    std::uint32_t received = 0;
    for (const std::uint8_t counter : {std::uint8_t{50}, std::uint8_t{51}}) {
        const std::vector<std::uint8_t> packet = custom_packet(counter);
        CHECK(thermometer.receive(210'000, {.sender = sender, .data = packet}));
        ++received;
        CHECK(thermometer.statistics().received() == received);
        CHECK(thermometer.statistics().lost() == 49);
    }
}

TEST_CASE("BLE connected mode: another address drops the value of a read under way, which still teaches the handles") {
    BleThermometer thermometer = chosen(0);
    CHECK_FALSE(send(thermometer, 5000, stock_packet()));
    thermometer.start_read(5000);
    thermometer.read_step_done(5010);
    CHECK(thermometer.set_address(5050, "a4:c1:38:01:02:04"));
    CHECK_FALSE(thermometer.read_finished(5080, kValue, -1));
    CHECK_FALSE(thermometer.is_ready());
    CHECK(thermometer.rssi_dbm() == 0);
    CHECK(thermometer.statistics().received() == 0);
    CHECK(thermometer.statistics().lost() == 0);
    CHECK(thermometer.schedule().next_read_ms() == 125'080);  // from the value on
    CHECK(thermometer.check_guard(100'000) == Action::None);
    const BleAddress sender = {{0xA4, 0xC1, 0x38, 0x01, 0x02, 0x04}};
    const std::vector<std::uint8_t> packet = stock_packet();
    CHECK_FALSE(thermometer.receive(110'000, {.sender = sender, .data = packet}));
    CHECK(thermometer.peer() == sender);
    CHECK_FALSE(thermometer.read_is_due(125'079));
    CHECK(thermometer.read_is_due(125'080));
    thermometer.start_read(125'080);
    thermometer.read_step_done(125'080);
    CHECK(thermometer.schedule().step() == ReadStep::ReadValue);
    CHECK(thermometer.read_finished(125'080, kValue, -70));  // only that one was dropped
    CHECK(thermometer.is_good(125'080));
}

TEST_CASE("BLE connected mode: another address forgets the handles") {
    BleThermometer thermometer = chosen(0);
    CHECK_FALSE(send(thermometer, 1000, stock_packet()));
    read_value(thermometer, 1000);
    CHECK(thermometer.set_address(2000, "a4:c1:38:01:02:04"));
    CHECK(thermometer.set_address(3000, kConfigured));
    CHECK_FALSE(send(thermometer, 4000, stock_packet()));
    thermometer.start_read(121'500);
    thermometer.read_step_done(121'500);
    CHECK(thermometer.schedule().step() == ReadStep::FindService);
}

TEST_CASE("BLE connected mode: a value that is refused is a failed read also after another address") {
    BleThermometer thermometer = being_read(0);
    CHECK(thermometer.set_address(201'000, "a4:c1:38:01:02:04"));
    CHECK_FALSE(thermometer.read_finished(202'000, {}, -1));
    CHECK(thermometer.statistics().lost() == 1);
}

TEST_CASE("BLE connected mode: source off cuts a read, a value that still comes is counted, not ready") {
    BleThermometer failed = being_read(1);
    failed.set_enabled(201'000, false);
    CHECK(failed.schedule().is_cut());
    failed.read_failed(202'000);
    CHECK(failed.statistics().lost() == 1);
    CHECK(failed.schedule().next_read_ms() == 204'000);

    BleThermometer thermometer = being_read(1);
    thermometer.set_enabled(201'000, false);
    CHECK(thermometer.read_finished(202'000, kValue, -1));
    CHECK(thermometer.statistics().received() == 2);
    CHECK(thermometer.rssi_dbm() == -1);
    CHECK_FALSE(thermometer.is_ready());
    thermometer.set_enabled(203'000, true);
    CHECK_FALSE(thermometer.is_ready());
    CHECK_FALSE(send(thermometer, 330'000, stock_packet()));
    thermometer.start_read(330'000);
    thermometer.read_step_done(330'000);
    CHECK(thermometer.schedule().step() == ReadStep::ReadValue);  // the handles are kept
}

TEST_CASE("BLE connected mode: a scan of the user cuts a read, a value that still comes is taken") {
    BleThermometer failed = being_read(1);
    failed.start_scan();
    CHECK(failed.schedule().is_cut());
    failed.read_failed(202'000);
    CHECK(failed.statistics().lost() == 1);
    CHECK(failed.schedule().next_read_ms() == 207'000);

    BleThermometer thermometer = being_read(0);
    thermometer.start_scan();
    CHECK(thermometer.read_finished(202'000, kValue, -1));
    CHECK(thermometer.is_good(202'000));
    CHECK(thermometer.statistics().received() == 1);
    CHECK(thermometer.schedule().next_read_ms() == 322'500);
}

TEST_CASE("BLE connected mode: an end without a read changes nothing") {
    BleThermometer thermometer = chosen(0);
    thermometer.read_failed(1000);
    CHECK_FALSE(thermometer.read_finished(1000, kValue, -1));
    CHECK_FALSE(thermometer.is_ready());
    CHECK(thermometer.statistics().lost() == 0);
}

TEST_CASE("BLE connected mode: a read that hangs costs the stack, then the unit") {
    BleThermometer thermometer = chosen(0);
    CHECK_FALSE(send(thermometer, 1000, stock_packet()));
    thermometer.start_read(1000);
    thermometer.read_step_done(60'000);  // does not renew the time
    CHECK(thermometer.check_guard(68'999) == Action::None);
    CHECK(thermometer.check_guard(69'000) == Action::RestartStack);
    CHECK_FALSE(thermometer.schedule().is_on());
    CHECK(thermometer.check_guard(200'000) == Action::None);
    CHECK_FALSE(send(thermometer, 200'000, stock_packet()));
    CHECK_FALSE(thermometer.read_is_due(200'000));
    CHECK(thermometer.check_guard(200'000) == Action::RestartUnit);
}

// The application ends every step at its limit instead of asking the guard. The limits together must be shorter.
TEST_CASE("BLE connected mode: a driver that keeps the time limits never needs the guard") {
    constexpr std::uint32_t kPassMs = 50;
    BleThermometer thermometer = chosen(0);
    CHECK_FALSE(send(thermometer, 1000, stock_packet()));
    thermometer.start_read(1000);
    int steps_done = 0;  // three are done in their last pass, the fourth one never ends
    std::uint32_t now_ms = 1000;
    while (thermometer.schedule().step() != ot3::sensors::ReadStep::None) {
        now_ms += kPassMs;
        REQUIRE(thermometer.check_guard(now_ms) == Action::None);
        if (steps_done < 3 && thermometer.read_has_timed_out(now_ms + kPassMs)) {
            thermometer.read_step_done(now_ms);
            ++steps_done;
        } else if (thermometer.read_has_timed_out(now_ms)) {
            thermometer.read_failed(now_ms);
        }
    }
    CHECK(steps_done == 3);
    CHECK(now_ms <= 28'000);
    CHECK(thermometer.check_guard(now_ms + 200'000) == Action::None);
}

TEST_CASE("BLE connected mode: a read that fails after the restart of the stack") {
    BleThermometer thermometer = chosen(0);
    CHECK_FALSE(send(thermometer, 1000, stock_packet()));
    thermometer.start_read(1000);
    CHECK(thermometer.check_guard(69'000) == Action::RestartStack);
    thermometer.read_failed(70'000);
    CHECK(thermometer.statistics().lost() == 1);
    CHECK_FALSE(send(thermometer, 80'000, stock_packet()));
    CHECK(thermometer.read_is_due(80'000));
    CHECK(thermometer.check_guard(300'000) == Action::None);
}

}  // namespace
}  // namespace ot3::sensors
