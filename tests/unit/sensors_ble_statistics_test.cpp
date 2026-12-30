// Received and lost values, average interval, text of the loss.
#include "ot3/sensors_ble_statistics.h"

#include <doctest/doctest.h>

#include <limits>

namespace ot3::sensors {
namespace {

constexpr std::uint32_t kCounterMax = std::numeric_limits<std::uint32_t>::max();

/// Statistics after a first value with this counter.
ReceptionStatistics after_first(std::uint32_t now_ms, std::uint8_t counter) {
    ReceptionStatistics statistics;
    statistics.value_arrived(now_ms, counter);
    return statistics;
}

TEST_CASE("BLE statistics: a value at the time 0 is a value too") {
    CHECK_FALSE(ReceptionStatistics().has_last_time());
    ReceptionStatistics statistics = after_first(0, 200);
    CHECK(statistics.has_last_time());
    statistics.start_again();
    CHECK(statistics.has_last_time());
    statistics.forget_last_time();
    CHECK_FALSE(statistics.has_last_time());
}

TEST_CASE("BLE statistics: the first value") {
    const ReceptionStatistics statistics = after_first(5000, 200);
    CHECK(statistics.has_value());
    CHECK(statistics.last_value_ms() == 5000);
    CHECK(statistics.received() == 1);
    CHECK(statistics.lost() == 0);
    CHECK(statistics.average_interval_ms() == 60'000);
    CHECK(after_first(5000, 255).received() == 1);

    ReceptionStatistics with_zero = after_first(5000, 0);
    CHECK(with_zero.received() == 0);
    with_zero.value_arrived(10'000, 1);
    CHECK(with_zero.received() == 1);
    CHECK(with_zero.average_interval_ms() == 46'250);
}

TEST_CASE("BLE statistics: lost values, repeats and a counter that goes back") {
    ReceptionStatistics statistics = after_first(1000, 10);
    statistics.value_arrived(1000, 14);
    CHECK(statistics.received() == 2);
    CHECK(statistics.lost() == 3);
    CHECK(statistics.loss_percent() == 60);
    CHECK(statistics.average_interval_ms() == 60'000);  // no time has passed
    statistics.value_arrived(1000, 14);
    statistics.value_arrived(1000, 13);
    CHECK(statistics.received() == 2);
    CHECK(statistics.lost() == 3);
    statistics.value_arrived(1000, 255);
    CHECK(statistics.lost() == 244);
}

TEST_CASE("BLE statistics: a difference of 254 is counted, one of 255 is not") {
    ReceptionStatistics statistics = after_first(1000, 0);
    statistics.value_arrived(2000, 255);
    CHECK(statistics.received() == 0);
    CHECK(statistics.lost() == 0);
    statistics = after_first(1000, 0);
    statistics.value_arrived(2000, 254);
    CHECK(statistics.received() == 1);
    CHECK(statistics.lost() == 253);
}

TEST_CASE("BLE statistics: the average takes differences of 1 to 32") {
    for (int difference = 0; difference <= 0xFF; ++difference) {
        ReceptionStatistics statistics = after_first(1000, 100);
        statistics.value_arrived(65'000, static_cast<std::uint8_t>(100 + difference));
        const std::uint32_t expected = difference >= 1 && difference <= 32
                                           ? (180'000U + (64'000U / static_cast<unsigned>(difference))) / 4U
                                           : 60'000U;
        CHECK(statistics.average_interval_ms() == expected);
    }
}

TEST_CASE("BLE statistics: less than 1 ms for each packet counts as 0 ms") {
    ReceptionStatistics statistics = after_first(1000, 10);
    statistics.value_arrived(1005, 20);
    CHECK(statistics.average_interval_ms() == 45'000);
}

TEST_CASE("BLE statistics: a value noted at the time 0 does not count for the average") {
    ReceptionStatistics statistics = after_first(0, 1);
    statistics.value_arrived(10'000, 2);
    CHECK(statistics.received() == 2);
    CHECK(statistics.average_interval_ms() == 60'000);
}

TEST_CASE("BLE statistics: the average is calculated in 32 bits") {
    ReceptionStatistics statistics = after_first(2000, 1);
    statistics.value_arrived(1000, 2);  // 2^32 - 1000 ms later
    CHECK(statistics.average_interval_ms() == 44'750);
    statistics = after_first(1, 1);
    statistics.value_arrived(kCounterMax, 33);
    CHECK(statistics.average_interval_ms() == (180'000U + 134'217'727U) / 4U);
}

TEST_CASE("BLE statistics: chosen again, counting goes on as if there had been no pause") {
    ReceptionStatistics statistics = after_first(1000, 8);
    statistics.value_arrived(11'000, 10);
    statistics.start_again();
    CHECK_FALSE(statistics.has_value());
    CHECK(statistics.received() == 2);
    CHECK(statistics.lost() == 1);
    CHECK(LossText(statistics).text() == "--");
    CHECK(statistics.loss_percent() == 0);
    statistics.value_arrived(91'000, 14);
    CHECK(statistics.received() == 3);
    CHECK(statistics.lost() == 4);
    CHECK(statistics.average_interval_ms() == ((3 * 46'250) + 20'000) / 4);  // over the whole pause
    CHECK(LossText(statistics).text() == "57% (3 / 4)");
}

TEST_CASE("BLE statistics: first values as the original counts them") {
    ReceptionStatistics statistics = after_first(1000, 0);
    statistics.value_arrived(2000, 5);
    CHECK(statistics.received() == 1);
    CHECK(statistics.lost() == 4);
    statistics = after_first(1000, 255);
    CHECK(statistics.received() == 1);
    statistics.value_arrived(2000, 0);
    CHECK(statistics.received() == 1);
    statistics.value_arrived(3000, 1);
    CHECK(statistics.received() == 2);
    CHECK(statistics.lost() == 0);
}

TEST_CASE("BLE statistics: another thermometer, average and last counter stay") {
    ReceptionStatistics statistics = after_first(1000, 10);
    statistics.value_arrived(11'000, 12);
    statistics.clear_counts();
    statistics.start_again();
    CHECK(statistics.received() == 0);
    CHECK(statistics.lost() == 0);
    CHECK(statistics.average_interval_ms() == 46'250);
    ReceptionStatistics same_counter = statistics;
    same_counter.value_arrived(21'000, 12);
    CHECK(same_counter.received() == 0);
    CHECK(LossText(same_counter).text() == "--");  // there is a value, but nothing was counted
    statistics.value_arrived(21'000, 3);
    CHECK(statistics.received() == 1);  // a first value, whatever its counter
    CHECK(statistics.lost() == 0);
}

TEST_CASE("BLE statistics: failed reads") {
    ReceptionStatistics statistics;
    statistics.read_failed(1);
    CHECK(statistics.lost() == 1);
    CHECK(statistics.loss_percent() == 0);
    CHECK(LossText(statistics).text() == "--");  // no value yet
    statistics.value_arrived(5000, 2);
    CHECK(statistics.received() == 1);
    CHECK(statistics.lost() == 1);
    CHECK(statistics.loss_percent() == 50);
    statistics.read_failed(3);
    statistics.value_arrived(45'000, 4);
    CHECK(statistics.received() == 2);
    CHECK(statistics.lost() == 2);                      // each failure once
    CHECK(statistics.average_interval_ms() == 55'000);  // over the time since the last value
    for (std::uint8_t number = 5; number <= 7; ++number) {
        statistics.read_failed(number);
    }
    statistics.value_arrived(171'100, 8);
    CHECK(statistics.lost() == 5);
    CHECK(statistics.average_interval_ms() == ((3 * 55'000) + 126'100) / 4);
}

TEST_CASE("BLE statistics: text of the loss") {
    CHECK(LossText(ReceptionStatistics{}).text() == "--");
    CHECK(LossText(after_first(1000, 0)).text() == "--");
    ReceptionStatistics statistics = after_first(1000, 1);
    CHECK(LossText(statistics).text() == "0% (1 / 0)");
    statistics.value_arrived(1000, 201);
    CHECK(LossText(statistics).text() == "99% (2 / 199)");
}

}  // namespace
}  // namespace ot3::sensors
