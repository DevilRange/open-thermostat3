// The Bluetooth thermometer as a source: address, on and off, when it is ready and good.
// Connected mode as a whole is in sensors_ble_connected_mode_test.cpp.
#include "ot3/sensors_ble_thermometer.h"

#include <doctest/doctest.h>

#include <limits>

#include "sensors_ble_bench.h"

namespace ot3::sensors {
namespace {

using namespace test;

constexpr std::uint32_t kCounterMax = std::numeric_limits<std::uint32_t>::max();

TEST_CASE("BLE thermometer: values of a packet") {
    BleThermometer thermometer = chosen(1000);
    CHECK_FALSE(thermometer.is_ready());
    CHECK_FALSE(thermometer.is_good(1000));
    CHECK(send(thermometer, 5000, custom_packet(1)));
    CHECK(thermometer.is_ready());
    CHECK(thermometer.is_good(5000));
    CHECK(thermometer.values().temperature_c == 21.0F);
    CHECK(thermometer.rssi_dbm() == -61);
    CHECK(thermometer.age_ms(6000) == 1000);
    CHECK(thermometer.statistics().received() == 1);
}

TEST_CASE("BLE thermometer: packets of another device or format count for nothing") {
    BleThermometer thermometer = chosen(0);
    CHECK(send(thermometer, 5000, custom_packet(1)));
    const std::vector<std::uint8_t> packet = custom_packet(2);
    const BleAddress other = {{0xA4, 0xC1, 0x38, 0x01, 0x02, 0x04}};
    CHECK_FALSE(thermometer.receive(6000, {.sender = other, .data = packet}));
    CHECK_FALSE(send(thermometer, 6000, {0x02, 0x01, 0x06}));
    CHECK(thermometer.age_ms(6000) == 1000);
    CHECK(thermometer.statistics().received() == 1);
}

TEST_CASE("BLE thermometer: an address with another prefix is refused also if it is the configured one") {
    BleThermometer thermometer = chosen(0);
    CHECK(thermometer.set_address(0, "a4:c1:39:01:02:03"));
    const BleAddress sender = {{0xA4, 0xC1, 0x39, 0x01, 0x02, 0x03}};
    const std::vector<std::uint8_t> custom = custom_packet(1);
    const std::vector<std::uint8_t> stock = stock_packet();
    CHECK_FALSE(thermometer.receive(5000, {.sender = sender, .data = custom}));
    CHECK_FALSE(thermometer.receive(5000, {.sender = sender, .data = stock}));
    CHECK_FALSE(thermometer.is_ready());
    CHECK_FALSE(thermometer.read_is_due(5000));
}

TEST_CASE("BLE thermometer: an address that does not have 17 characters is emptied") {
    for (const std::string_view invalid : {"", "null", "a4:c1:38:01:02:0", "a4:c1:38:01:02:03 "}) {
        CAPTURE(invalid);
        BleThermometer thermometer = chosen(0);
        CHECK(send(thermometer, 5000, custom_packet(1)));
        CHECK_FALSE(thermometer.set_address(6000, invalid));
        CHECK_FALSE(thermometer.is_ready());
        CHECK_FALSE(send(thermometer, 7000, custom_packet(2)));
        CHECK(thermometer.set_address(8000, kConfigured));
        CHECK(send(thermometer, 9000, custom_packet(3)));
        CHECK(thermometer.statistics().received() == 1);
    }
}

TEST_CASE("BLE thermometer: an address in upper case is valid, but never found") {
    BleThermometer thermometer = chosen(0);
    CHECK(thermometer.set_address(0, "A4:C1:38:01:02:03"));
    CHECK_FALSE(send(thermometer, 5000, custom_packet(1)));
}

TEST_CASE("BLE thermometer: the same address again changes nothing") {
    BleThermometer thermometer = chosen(0);
    CHECK(send(thermometer, 5000, custom_packet(1)));
    CHECK_FALSE(send(thermometer, 5000, stock_packet()));
    CHECK(thermometer.set_address(6000, kConfigured));
    thermometer.set_enabled(6000, true);
    CHECK(thermometer.is_good(6000));
    CHECK(thermometer.statistics().received() == 1);
    CHECK(thermometer.schedule().is_on());
}

TEST_CASE("BLE thermometer: a new address clears the counts, not the average, the counter and the old values") {
    BleThermometer thermometer = chosen(0);
    CHECK(send(thermometer, 1000, custom_packet(1)));
    CHECK(send(thermometer, 11'000, custom_packet(3)));
    CHECK(thermometer.set_address(12'000, "a4:c1:38:01:02:04"));
    CHECK_FALSE(thermometer.is_ready());
    CHECK_FALSE(thermometer.is_good(12'000));
    CHECK(thermometer.statistics().received() == 0);
    CHECK(thermometer.statistics().lost() == 0);
    CHECK(thermometer.statistics().average_interval_ms() == 46'250);
    CHECK(thermometer.values().temperature_c == 21.0F);
    CHECK_FALSE(send(thermometer, 13'000, custom_packet(4)));  // the old one
    const BleAddress sender = {{0xA4, 0xC1, 0x38, 0x01, 0x02, 0x04}};
    const std::vector<std::uint8_t> packet = custom_packet(3);
    CHECK(thermometer.receive(14'000, {.sender = sender, .data = packet}));
    CHECK(thermometer.is_good(14'000));
    CHECK(thermometer.statistics().received() == 0);  // the counter was at 3 already
}

TEST_CASE("BLE thermometer: the first value after a change of the address leaves the average alone") {
    const BleAddress sender = {{0xA4, 0xC1, 0x38, 0x01, 0x02, 0x04}};
    const std::vector<std::uint8_t> packet = custom_packet(9);
    const auto after_two_values = [] {
        BleThermometer thermometer = chosen(0);
        CHECK(send(thermometer, 1000, custom_packet(6)));
        CHECK(send(thermometer, 11'000, custom_packet(7)));
        CHECK(thermometer.statistics().average_interval_ms() == 47'500);
        return thermometer;
    };
    BleThermometer changed = after_two_values();
    CHECK(changed.set_address(12'000, "a4:c1:38:01:02:04"));
    CHECK(changed.receive(111'000, {.sender = sender, .data = packet}));
    CHECK(changed.statistics().average_interval_ms() == 47'500);
    BleThermometer emptied = after_two_values();
    CHECK_FALSE(emptied.set_address(12'000, ""));
    CHECK(emptied.set_address(13'000, kConfigured));
    CHECK(send(emptied, 111'000, packet));
    CHECK(emptied.statistics().average_interval_ms() == 47'500);
    BleThermometer switched = after_two_values();
    switched.set_enabled(12'000, false);
    switched.set_enabled(13'000, true);
    CHECK(send(switched, 111'000, packet));
    CHECK(switched.statistics().average_interval_ms() == 48'125);
}

TEST_CASE("BLE thermometer: while another source is chosen nothing is taken, and the pause counts for the average") {
    BleThermometer thermometer = chosen(0);
    CHECK(send(thermometer, 1000, custom_packet(1)));
    CHECK(send(thermometer, 11'000, custom_packet(2)));
    thermometer.set_enabled(12'000, false);
    CHECK_FALSE(thermometer.is_ready());
    CHECK_FALSE(thermometer.is_good(12'000));
    CHECK_FALSE(send(thermometer, 21'000, custom_packet(3)));
    CHECK_FALSE(send(thermometer, 21'000, stock_packet()));
    thermometer.set_enabled(30'000, true);
    CHECK_FALSE(thermometer.is_ready());
    CHECK_FALSE(thermometer.schedule().is_on());
    CHECK(send(thermometer, 111'000, custom_packet(4)));
    CHECK(thermometer.is_good(111'000));
    CHECK(thermometer.statistics().received() == 3);
    CHECK(thermometer.statistics().lost() == 1);  // the pause does not count as one
    CHECK(thermometer.statistics().average_interval_ms() == ((3 * 47'500) + 50'000) / 4);
}

TEST_CASE("BLE thermometer: a repeated packet restarts the age, but is not counted") {
    BleThermometer thermometer = chosen(0);
    CHECK(send(thermometer, 5000, custom_packet(1)));
    CHECK(send(thermometer, 9000, custom_packet(1)));
    CHECK(thermometer.age_ms(9000) == 0);
    CHECK(thermometer.statistics().received() == 1);
}

TEST_CASE("BLE thermometer: a stock packet leaves counts, average and age alone") {
    BleThermometer thermometer = chosen(0);
    CHECK(send(thermometer, 1000, custom_packet(1)));
    CHECK(send(thermometer, 11'000, custom_packet(3)));
    CHECK_FALSE(send(thermometer, 12'000, stock_packet()));
    CHECK(thermometer.is_ready());
    CHECK(thermometer.statistics().received() == 2);
    CHECK(thermometer.statistics().lost() == 1);
    CHECK(thermometer.statistics().average_interval_ms() == 46'250);
    CHECK(thermometer.age_ms(12'000) == 1000);
    CHECK(thermometer.values().temperature_c == 21.0F);
    CHECK(send(thermometer, 21'000, custom_packet(4)));
    CHECK(thermometer.statistics().received() == 3);
    CHECK(thermometer.statistics().lost() == 1);
}

TEST_CASE("BLE thermometer: age limit from 90 to 480 s, also across the wrap of the counter") {
    struct Case {
        std::uint32_t interval_ms;
        std::uint32_t limit_ms;
    };
    for (const auto& [interval_ms, limit_ms] :
         {Case{1000, 90'000}, Case{50'000, 150'000}, Case{300'000, 480'000}, Case{1'500'000'000, 480'000}}) {
        CAPTURE(interval_ms);
        std::uint32_t now_ms = kCounterMax - (interval_ms * 2);
        BleThermometer thermometer = chosen(now_ms);
        std::uint8_t counter = 0;
        for (int i = 0; i < 100; ++i) {  // until the average has settled
            CHECK(send(thermometer, now_ms, custom_packet(counter)));
            ++counter;
            now_ms += interval_ms;
        }
        now_ms -= interval_ms;
        CHECK(thermometer.is_good(now_ms + limit_ms - 10));
        CHECK_FALSE(thermometer.is_good(now_ms + limit_ms + 1));
        CHECK(thermometer.is_ready());
        CHECK(send(thermometer, now_ms + limit_ms + 1, custom_packet(counter)));
        CHECK(thermometer.is_good(now_ms + limit_ms + 1));
    }
}

TEST_CASE("B117: a thermometer that has failed stays failed until its next value") {
    for (const bool repaired : {false, true}) {
        CAPTURE(repaired);
        SensorDeviations deviations = kOriginal;
        deviations.failure_lasts_until_value = repaired;
        BleThermometer thermometer = chosen(0, deviations);
        const std::uint32_t value_ms = 1000;
        CHECK(send(thermometer, value_ms, custom_packet(1)));
        thermometer.update(value_ms + 180'000);
        CHECK(thermometer.is_good(value_ms + 180'000));
        CHECK_FALSE(thermometer.is_good(value_ms + 180'001));
        thermometer.update(value_ms + 480'001);
        thermometer.update(value_ms);  // 49.7 days after the value
        CHECK(thermometer.is_ready());
        CHECK(thermometer.is_good(value_ms) == !repaired);
        CHECK(thermometer.is_good(value_ms + 180'000) == !repaired);
        CHECK_FALSE(thermometer.is_good(value_ms + 180'001));
        CHECK(send(thermometer, value_ms + 1, custom_packet(2)));
        CHECK(thermometer.is_good(value_ms + 1));
    }
}

TEST_CASE("B117: a longer limit still counts for a value that is younger than the longest one") {
    BleThermometer thermometer = chosen(0);
    CHECK(send(thermometer, 1000, custom_packet(1)));
    thermometer.update(191'000);
    CHECK_FALSE(thermometer.is_good(191'000));
    CHECK_FALSE(send(thermometer, 191'000, stock_packet()));
    CHECK(thermometer.is_good(191'000));  // 240 s in connected mode, as in the original
}

TEST_CASE("B118: a thermometer that never answers has failed after 180 s") {
    for (const bool repaired : {false, true}) {
        CAPTURE(repaired);
        SensorDeviations deviations = kOriginal;
        deviations.silence_from_start_fails = repaired;
        BleThermometer thermometer = chosen(1000, deviations);
        thermometer.update(181'000);
        CHECK_FALSE(thermometer.is_ready());
        thermometer.update(181'001);
        CHECK(thermometer.is_ready() == repaired);
        CHECK_FALSE(thermometer.is_good(181'001));
        thermometer.update(1000);  // 49.7 days after the start
        CHECK(thermometer.is_ready() == repaired);
        CHECK(send(thermometer, 2000, custom_packet(1)));
        CHECK(thermometer.is_ready());
        CHECK(thermometer.is_good(2000));
    }
}

TEST_CASE("B118: the limit may end exactly at the wrap of the counter") {
    const std::uint32_t start_ms = std::uint32_t{0} - 180'000;
    BleThermometer thermometer = chosen(start_ms);
    thermometer.update(0);
    CHECK_FALSE(thermometer.is_ready());
    thermometer.update(1);
    CHECK(thermometer.is_ready());
}

TEST_CASE("B118: the time starts again with a new address and with the choice of the source") {
    BleThermometer thermometer = chosen(0);
    CHECK(thermometer.set_address(100'000, "a4:c1:38:01:02:04"));
    thermometer.update(280'000);
    CHECK_FALSE(thermometer.is_ready());
    thermometer.update(280'001);
    CHECK(thermometer.is_ready());
    CHECK_FALSE(thermometer.set_address(300'000, ""));  // without an address nothing can come either
    CHECK_FALSE(thermometer.is_ready());
    thermometer.update(480'001);
    CHECK(thermometer.is_ready());
    thermometer.set_enabled(500'000, false);
    thermometer.update(900'000);
    CHECK_FALSE(thermometer.is_ready());
    thermometer.set_enabled(900'000, true);
    thermometer.update(1'080'000);
    CHECK_FALSE(thermometer.is_ready());
    thermometer.update(1'080'001);
    CHECK(thermometer.is_ready());
}

}  // namespace
}  // namespace ot3::sensors
