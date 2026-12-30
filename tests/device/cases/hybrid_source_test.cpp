// B71: Hybrid learns which sensor the room value comes from. The settings pass and the OpenTherm task work as on the
// device, the house and its sensors are played.
#include <doctest/doctest.h>

#include <cstdint>
#include <functional>

#include "boiler_part.h"
#include "cases/boiler_bench.h"
#include "ot3/settings_pass.h"

namespace {

using ot3::control::RawMeasurement;
using ot3::control::RoomSource;
using ot3::device_test::BoilerBench;

constexpr float kFrostC = -5.0F;
constexpr float kTargetC = 21.0F;
constexpr float kRoomC = 20.0F;

/// The sensor in the unit, which always measures what the test says.
class PlayedSensor final : public ot3::control::BuiltinSensorPort {
public:
    [[nodiscard]] bool initialise() override { return true; }
    [[nodiscard]] bool start_measurement() override { return true; }
    [[nodiscard]] RawMeasurement read_measurement() override {
        constexpr float kFullScale = 1'048'576.0F;  // of the AHT20: 200 degrees from -50 on
        const float share = (temperature_c + 50.0F) / 200.0F;
        return {.status = RawMeasurement::Status::Done,
                .temperature_raw = static_cast<std::uint32_t>(share * kFullScale)};
    }

    float temperature_c = kRoomC;
};

/// Frost outside, the boiler burns, and the room is measured by a Bluetooth thermometer.
class House {
public:
    explicit House(BoilerBench& bench) : bench_(bench) {
        settings.heating.mode = ot3::control::HeatingMode::Heat;
        settings.heating.algorithm = ot3::control::Algorithm::Hybrid;
        settings.heating.room_setpoint_c = kTargetC;
        settings.sensors.room_source = RoomSource::Ble;
        settings.sensors.fallback_to_builtin = true;
        thermometer_shows(kRoomC);
        bench.values = {{0, 0x030A}, {25, 0x2D00}};
        live(600);
    }

    void live(int seconds) {
        for (int second = 0; second < seconds; ++second) {
            ot3::app::BoilerInput input;
            input.orders = sensors.run(bench_.now_ms, settings, changed_, readings_, builtin);
            input.orders.outside_c = kFrostC;
            changed_ = false;
            bench_.part.tell(input);
            bench_.work_until(bench_.now_ms + 1'000);
        }
    }

    void thermometer_shows(float room_c) { readings_.ble = {.ready = true, .good = true, .value_c = room_c}; }
    void thermometer_fails() { readings_.ble.good = false; }
    void choose(RoomSource source) {
        settings.sensors.room_source = source;
        changed_ = true;
    }

    /// Whether a window seems to be open within so many seconds.
    [[nodiscard]] bool sees_window(int seconds) {
        for (int second = 0; second < seconds && !window_open(); ++second) {
            live(1);
        }
        return window_open();
    }
    [[nodiscard]] bool window_open() const { return bench_.part.state().hybrid.window_open; }
    [[nodiscard]] bool asks_for_heat() const { return bench_.part.state().requests.heating; }

    PlayedSensor builtin;
    ot3::control::ControlSettings settings;
    ot3::control::SettingsPass sensors{ot3::firmware_deviations()};

private:
    BoilerBench& bench_;
    ot3::control::SourceReadings readings_;
    bool changed_ = true;
};

void in_a_house(const std::function<void(House&)>& body) {
    BoilerBench::run({}, [&](BoilerBench& bench) {
        House house(bench);
        REQUIRE(house.asks_for_heat());
        REQUIRE_FALSE(house.window_open());
        body(house);
    });
}

}  // namespace

TEST_CASE("a step of the room value by -0.5 K is no open window, one by -0.6 K is (B71)") {
    in_a_house([](House& house) {
        house.thermometer_shows(kRoomC - 0.5F);
        CHECK_FALSE(house.sees_window(1'200));
        CHECK(house.asks_for_heat());
    });
    in_a_house([](House& house) {
        house.thermometer_shows(kRoomC - 0.6F);
        CHECK(house.sees_window(1'200));
        CHECK_FALSE(house.asks_for_heat());
    });
}

TEST_CASE("another room sensor ends the pause for an open window at once, whatever it shows (B71)") {
    constexpr float kAfterDropC = kRoomC - 1.5F;
    for (const float difference_k : {1.5F, -1.5F, 0.0F}) {
        for (const bool is_fallback : {true, false}) {
            CAPTURE(difference_k);
            CAPTURE(is_fallback);
            in_a_house([&](House& house) {
                house.thermometer_shows(kAfterDropC);
                REQUIRE(house.sees_window(60));
                REQUIRE_FALSE(house.asks_for_heat());
                house.builtin.temperature_c = kAfterDropC + difference_k;
                house.live(60);  // the built-in sensor has measured it
                REQUIRE(house.window_open());
                if (is_fallback) {
                    house.thermometer_fails();  // the built-in sensor stands in (F01), the setting stays as it is
                } else {
                    house.choose(RoomSource::Builtin);
                }
                house.live(2);
                CHECK_FALSE(house.window_open());
                CHECK(house.asks_for_heat());
                CHECK_FALSE(house.sees_window(1'200));  // neither is the step between the two sensors a window
                CHECK(house.asks_for_heat());
            });
        }
    }
}
