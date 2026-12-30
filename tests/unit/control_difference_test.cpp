// F01: the learned difference between the chosen room sensor and the built-in one.
#include <doctest/doctest.h>

#include <limits>

#include "ot3/fallback_limits.h"
#include "ot3/sensor_difference.h"

namespace {

using namespace ot3::control;
using ot3::sensors::usable_address;

constexpr RoomSensor kPushed{.source = RoomSource::Pushed};
constexpr RoomSensor kExternal{.source = RoomSource::External};
const RoomSensor kBle{.source = RoomSource::Ble, .ble_address = usable_address("a4:c1:38:01:02:03")};
const RoomSensor kOtherBle{.source = RoomSource::Ble, .ble_address = usable_address("a4:c1:38:01:02:04")};

constexpr std::uint32_t kDayMs = 24 * fallback::kHourMs;

/// Observes once a second, as the settings pass does.
void observe(SensorDifference& difference, std::uint32_t& now_ms, std::uint32_t duration_ms, float difference_k) {
    for (std::uint32_t done_ms = 0; done_ms < duration_ms; done_ms += 1000) {
        difference.observe(now_ms, difference_k);
        now_ms += 1000;
    }
}

TEST_CASE("sensor difference: known after 6 h, the plain average until then") {
    SensorDifference difference;
    std::uint32_t now_ms = 5000;
    observe(difference, now_ms, 3 * fallback::kHourMs, -1.0F);
    observe(difference, now_ms, (3 * fallback::kHourMs) - fallback::kMinuteMs, -2.0F);
    CHECK_FALSE(difference.learned_k().has_value());
    observe(difference, now_ms, fallback::kMinuteMs, -2.0F);
    CHECK(difference.learned_k().value_or(0.0F) == doctest::Approx(-1.5).epsilon(0.001));
}

TEST_CASE("sensor difference: follows slowly, half of a change within a day") {
    SensorDifference difference;
    std::uint32_t now_ms = 5000;
    observe(difference, now_ms, 2 * kDayMs, 0.0F);
    observe(difference, now_ms, fallback::kHourMs, 1.0F);
    CHECK(difference.learned_k().value_or(0.0F) < 0.05F);
    observe(difference, now_ms, kDayMs - fallback::kHourMs, 1.0F);
    CHECK(difference.learned_k().value_or(0.0F) == doctest::Approx(0.632).epsilon(0.01));
}

TEST_CASE("sensor difference: at most 3 K, and values that are no numbers do not count") {
    for (const float sign : {-1.0F, 1.0F}) {
        SensorDifference difference;
        std::uint32_t now_ms = 5000;
        observe(difference, now_ms, 7 * fallback::kHourMs, sign * 40.0F);
        CHECK(difference.learned_k().value_or(0.0F) == sign * 3.0F);
        observe(difference, now_ms, fallback::kHourMs, std::numeric_limits<float>::quiet_NaN());
        observe(difference, now_ms, fallback::kHourMs, std::numeric_limits<float>::infinity());
        CHECK(difference.learned_k().value_or(0.0F) == sign * 3.0F);
    }
}

TEST_CASE("sensor difference: a single value counts for 3 K at most") {
    SensorDifference difference;
    std::uint32_t now_ms = 5000;
    observe(difference, now_ms, 6 * fallback::kHourMs, -2.0F);
    observe(difference, now_ms, 2 * fallback::kHourMs, 40.0F);
    CHECK(difference.learned_k().value_or(0.0F) == doctest::Approx(-0.75).epsilon(0.001));  // 6 h -2 K, 2 h +3 K
}

TEST_CASE("sensor difference: the limit itself is known again after a restart, also after another sensor") {
    for (const float earlier : {-2.97F, 0.7F, 2.97F}) {
        for (const float limit : {3.0F, -3.0F}) {
            SensorDifference difference;
            std::uint32_t now_ms = 5000;
            difference.choose(kExternal);
            observe(difference, now_ms, 6 * fallback::kHourMs, earlier);
            difference.choose(kBle);
            observe(difference, now_ms, 6 * fallback::kHourMs, 2 * limit);
            const std::optional<StoredDifference> stored = difference.take_to_store(now_ms);
            REQUIRE(stored.has_value());
            CHECK(stored->difference_k == limit);
            SensorDifference after;
            CHECK(after.restore(*stored));
        }
    }
}

TEST_CASE("sensor difference: one observation a minute, also across the wrap of the counter") {
    SensorDifference difference;
    std::uint32_t now_ms = std::uint32_t{0} - (3 * fallback::kHourMs);
    observe(difference, now_ms, (6 * fallback::kHourMs) - fallback::kMinuteMs, 1.0F);
    CHECK_FALSE(difference.learned_k().has_value());
    observe(difference, now_ms, fallback::kMinuteMs, 1.0F);
    CHECK(difference.learned_k().has_value());
}

TEST_CASE("sensor difference: another sensor starts from nothing, the same one goes on") {
    SensorDifference difference;
    std::uint32_t now_ms = 5000;
    difference.choose(kBle);
    observe(difference, now_ms, 7 * fallback::kHourMs, 1.0F);
    difference.choose(kBle);
    CHECK(difference.learned_k().has_value());
    difference.choose(kExternal);
    CHECK_FALSE(difference.learned_k().has_value());
    observe(difference, now_ms, 6 * fallback::kHourMs, -1.0F);
    CHECK(difference.learned_k().value_or(0.0F) == doctest::Approx(-1.0));  // nothing left of the one before
    difference.choose(kBle);
    observe(difference, now_ms, 6 * fallback::kHourMs, -1.0F);
    CHECK(difference.learned_k().has_value());
    difference.choose(kOtherBle);
    CHECK_FALSE(difference.learned_k().has_value());
}

TEST_CASE("sensor difference: the address belongs to the sensor only for Bluetooth") {
    SensorSettings settings;
    settings.ble_address = kBle.ble_address;
    settings.room_source = RoomSource::Pushed;
    CHECK(room_sensor(settings) == kPushed);
    settings.room_source = RoomSource::Ble;
    CHECK(room_sensor(settings) == kBle);
    CHECK_FALSE(room_sensor(settings) == kOtherBle);
}

TEST_CASE("sensor difference: stored when known, then after a day at the earliest and only if it has changed") {
    SensorDifference difference;
    std::uint32_t now_ms = 5000;
    difference.choose(kBle);
    observe(difference, now_ms, 6 * fallback::kHourMs, 1.0F);
    const std::optional<StoredDifference> first = difference.take_to_store(now_ms);
    REQUIRE(first.has_value());
    CHECK(first->sensor == kBle);
    CHECK(first->difference_k == doctest::Approx(1.0));
    const std::uint32_t stored_ms = now_ms;
    CHECK_FALSE(difference.take_to_store(now_ms).has_value());
    observe(difference, now_ms, kDayMs - 1000, 2.0F);
    CHECK_FALSE(difference.take_to_store(now_ms).has_value());
    CHECK(now_ms - stored_ms == kDayMs - 1000);
    now_ms += 1000;
    CHECK(difference.take_to_store(now_ms).has_value());
    observe(difference, now_ms, 2 * kDayMs, difference.learned_k().value_or(0.0F));
    CHECK_FALSE(difference.take_to_store(now_ms).has_value());
}

TEST_CASE("sensor difference: at most one store a day, however often the source is changed") {
    SensorDifference difference;
    std::uint32_t now_ms = 5000;
    int stores = 0;
    for (int i = 0; i < 12; ++i) {  // 3.5 days
        difference.choose(i % 2 == 0 ? kBle : kExternal);
        for (int hour = 0; hour < 7; ++hour) {
            observe(difference, now_ms, fallback::kHourMs, 1.0F);
            stores += difference.take_to_store(now_ms).has_value() ? 1 : 0;
        }
    }
    CHECK(stores == 3);  // after 6, 34 and 62 h: known only in the last hour of each 7
}

TEST_CASE("sensor difference: restored after a restart") {
    SensorDifference difference;
    CHECK(difference.restore({.sensor = kBle, .difference_k = -1.2F}));
    difference.choose(kBle);
    CHECK(difference.learned_k().value_or(0.0F) == -1.2F);
    std::uint32_t now_ms = 5000;
    CHECK_FALSE(difference.take_to_store(now_ms).has_value());
    observe(difference, now_ms, kDayMs - fallback::kMinuteMs, -2.0F);
    CHECK_FALSE(difference.take_to_store(now_ms).has_value());  // when it was stored is not known
    CHECK(difference.take_to_store(kDayMs).has_value());

    SensorDifference of_another;
    CHECK(of_another.restore({.sensor = kBle, .difference_k = -1.2F}));
    of_another.choose(kExternal);
    CHECK_FALSE(of_another.learned_k().has_value());
}

TEST_CASE("sensor difference: a stored value that cannot be ours is refused") {
    for (const float odd :
         {3.1F, -3.1F, std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity()}) {
        SensorDifference difference;
        CHECK_FALSE(difference.restore({.sensor = kBle, .difference_k = odd}));
        difference.choose(kBle);
        CHECK_FALSE(difference.learned_k().has_value());
    }
    for (const int source : {0, 4, 255}) {
        SensorDifference difference;
        CHECK_FALSE(difference.restore({.sensor = {.source = static_cast<RoomSource>(source)}, .difference_k = 1.0F}));
    }
}

}  // namespace
