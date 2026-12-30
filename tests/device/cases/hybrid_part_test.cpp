// The Hybrid algorithm in the OpenTherm task. How it controls is tested in core/, here only how it is called.
#include <doctest/doctest.h>

#include <cmath>
#include <cstdint>
#include <vector>

#include "boiler_part.h"
#include "cases/boiler_bench.h"
#include "ot3/deviations.h"
#include "ot3/ot_data_id.h"
#include "ot3/ot_frame.h"
#include "ot3/settings_pass.h"

namespace {

using ot3::app::BoilerInput;
using ot3::control::Algorithm;
using ot3::control::HeatingMode;
using ot3::control::RawMeasurement;
using ot3::device_test::BoilerBench;

constexpr std::uint32_t kMinuteMs = 60'000;

/// Frost outside, and a room that stays 4 K too cold.
BoilerInput cold_house(std::uint32_t revision, Algorithm algorithm) {
    BoilerInput input;
    input.orders.revision = revision;
    input.orders.heating.mode = HeatingMode::Heat;
    input.orders.heating.algorithm = algorithm;
    input.orders.heating.room_setpoint_c = 21.0F;
    input.orders.mode = {.ch_enable = true};
    input.orders.room = {.raw_c = 17.0F, .valid = true};
    input.orders.outside_c = -5.0F;
    return input;
}

/// It heats with a flow of 45 degrees.
const BoilerBench::Values kBurns{{0, 0x030A}, {25, 0x2D00}};

/// Always 15 degrees.
class ColdBuiltin final : public ot3::control::BuiltinSensorPort {
public:
    [[nodiscard]] bool initialise() override { return true; }
    [[nodiscard]] bool start_measurement() override { return true; }
    [[nodiscard]] RawMeasurement read_measurement() override {
        constexpr std::uint32_t k15Degrees = 340'787;
        return {.status = RawMeasurement::Status::Done, .temperature_raw = k15Degrees};
    }
};

/// The settings pass of the main loop and the boiler part. The room value falls from 19 to 15 degrees, because the
/// Bluetooth thermometer says so or because the built-in sensor stands in for it (F01). True if Hybrid saw a window.
bool fall_is_a_window(bool thermometer_fails) {
    bool found = false;
    BoilerBench::run({}, [&](BoilerBench& bench) {
        bench.values = kBurns;
        ColdBuiltin builtin;
        ot3::control::SettingsPass sensors(ot3::firmware_deviations());
        ot3::control::ControlSettings settings;
        settings.heating.mode = HeatingMode::Heat;
        settings.heating.algorithm = Algorithm::Hybrid;
        settings.heating.room_setpoint_c = 21.0F;
        settings.sensors.room_source = ot3::control::RoomSource::Ble;
        settings.sensors.fallback_to_builtin = true;
        ot3::control::SourceReadings readings;
        readings.ble = {.ready = true, .good = true, .value_c = 19.0F};
        const auto run_seconds = [&](int count) {
            for (int i = 0; i < count; ++i) {
                BoilerInput input;
                input.orders = sensors.run(bench.now_ms, settings, false, readings, builtin);
                bench.part.tell(input);
                bench.work_until(bench.now_ms + 1000);
                found = found || bench.part.state().hybrid.window_open;
            }
        };
        run_seconds(120);
        CHECK_FALSE(found);
        readings.ble = {.ready = true, .good = !thermometer_fails, .value_c = thermometer_fails ? 19.0F : 15.0F};
        run_seconds(1200);
        CHECK(sensors.orders().room_fallback.active == thermometer_fails);
        CHECK(bench.part.state().model.ch_active);
        CHECK(std::fabs(sensors.orders().room.raw_c - 15.0F) < 0.1F);
    });
    return found;
}

constexpr std::uint8_t kUsersLimit = 70;

/// The house of a user who has limited the modulation.
BoilerInput limited_house(std::uint32_t revision = 1) {
    BoilerInput input = cold_house(revision, Algorithm::Hybrid);
    input.orders.boiler.max_modulation_percent = kUsersLimit;
    return input;
}

/// The last modulation limit among the words, 255 if there is none.
int last_limit(const std::vector<std::uint32_t>& words) {
    int percent = 255;
    for (const std::uint32_t word : words) {
        const ot3::link::Frame frame = ot3::link::parse_word(word);
        if (frame.data_id == ot3::link::data_id::kMaxModulation) {
            percent = frame.data >> 8U;
        }
    }
    return percent;
}

/// The limit that has gone to the boiler in these minutes.
int limit_after(BoilerBench& bench, std::uint32_t minutes) {
    return last_limit(bench.work_until(bench.now_ms + (minutes * kMinuteMs)));
}

void start_calibration(BoilerBench& bench) {
    REQUIRE(bench.part.start_calibration(bench.now_ms));
    bench.part.tell(limited_house());
    CHECK(limit_after(bench, 1) == 0);
    CHECK(bench.part.state().calibrating);
}

}  // namespace

TEST_CASE("a sensor that stands in for a failed one is no open window for Hybrid (B71, F01)") {
    CHECK(fall_is_a_window(false));
    CHECK_FALSE(fall_is_a_window(true));
}

TEST_CASE("the reach assist raises the flow while Hybrid decides, and ends when something else does (B139)") {
    BoilerBench::run({}, [](BoilerBench& bench) {
        bench.values = kBurns;
        const auto flow_after = [&](std::uint32_t minutes) {
            bench.work_until(bench.now_ms + (minutes * kMinuteMs));
            return bench.part.state().flow_target_c;
        };
        bench.part.tell(cold_house(1, Algorithm::Hybrid));
        const float curve_c = flow_after(20);
        CHECK(std::fabs(flow_after(1) - curve_c) < 0.5F);
        const float raised_c = flow_after(100);
        CHECK(raised_c > curve_c + 4.0F);

        bench.part.tell(cold_house(2, Algorithm::Pid));
        flow_after(1);
        bench.part.tell(cold_house(3, Algorithm::Hybrid));
        CHECK(flow_after(3) < curve_c + 0.5F);  // falls by 3 K per minute, and the assist starts again at 0
    });
}

TEST_CASE("the calibration holds the modulation at 0 and finds the flow at the lowest power (04b, 4.4)") {
    BoilerBench::run({}, [](BoilerBench& bench) {
        constexpr std::uint32_t kHourMs = 60 * kMinuteMs;
        bench.values = kBurns;
        bench.part.tell(limited_house());
        CHECK(limit_after(bench, 2) == kUsersLimit);
        start_calibration(bench);
        CHECK(bench.part.state().flow_target_c == 65.0F);
        CHECK_FALSE(bench.part.start_calibration(bench.now_ms));  // it runs already
        CHECK(limit_after(bench, 9) == kUsersLimit);
        CHECK_FALSE(bench.part.state().calibrating);
        CHECK(bench.part.state().flow_target_c < 65.0F);
        CHECK_FALSE(bench.part.state().modulation_limit_ignored);
        bench.work_until(kHourMs + 2'000);
        const auto learned = bench.part.take_learned();
        REQUIRE(learned.has_value());
        CHECK(learned->lowest_flow_c == 45.0F);
    });
}

TEST_CASE("the calibration waits while the boiler makes hot water or does not burn for the heating (B107)") {
    struct Pause {
        const char* name;
        std::uint16_t status;
    };
    for (const Pause& pause : {Pause{"hot water with the heating on", 0x030E}, Pause{"hot water instead", 0x030C},
                               Pause{"a flame for neither", 0x0308}, Pause{"no flame", 0x0302}}) {
        CAPTURE(pause.name);
        BoilerBench::run({}, [&](BoilerBench& bench) {
            constexpr std::uint32_t kHourMs = 60 * kMinuteMs;
            bench.values = kBurns;
            bench.part.tell(limited_house());
            bench.work_until(kMinuteMs);
            start_calibration(bench);
            bench.values = {{0, pause.status}, {25, 0x3C00}};  // 60 degrees
            CHECK(limit_after(bench, 9) == 0);
            CHECK(bench.part.state().calibrating);
            bench.values = kBurns;
            CHECK(limit_after(bench, 5) == kUsersLimit);
            CHECK_FALSE(bench.part.state().calibrating);
            bench.work_until(kHourMs + 2'000);
            const auto learned = bench.part.take_learned();
            REQUIRE(learned.has_value());
            CHECK(learned->lowest_flow_c == 45.0F);
        });
    }
}

TEST_CASE("the calibration stays below the highest flow temperature of the emitters (B109)") {
    BoilerBench::run({}, [](BoilerBench& bench) {
        constexpr float kCapC = 40.0F;
        bench.values = kBurns;
        BoilerInput input = limited_house();
        input.hybrid.emitter_cap_c = kCapC;
        bench.part.tell(input);
        bench.work_until(kMinuteMs);
        REQUIRE(bench.part.start_calibration(bench.now_ms));
        bench.part.tell(input);
        CHECK(limit_after(bench, 1) == 0);
        CHECK(bench.part.state().calibrating);
        CHECK(bench.part.state().flow_target_c == kCapC);
    });
}

TEST_CASE(
    "frost protection asks for 35 degrees whatever the cap of the emitters is, and CH max is the last limit (B77d)") {
    BoilerBench::run({}, [](BoilerBench& bench) {
        BoilerInput input = limited_house();
        input.orders.heating.mode = HeatingMode::Off;
        input.orders.mode = {.ch_enable = false};
        input.orders.room = {.raw_c = 5.0F, .valid = true};
        input.hybrid.emitter_cap_c = 20.0F;
        bench.part.tell(input);
        bench.work_until(5 * kMinuteMs);
        CHECK(bench.part.state().flow_target_c == 35.0F);
        ++input.orders.revision;
        input.orders.heating.ch_max_c = 30.0F;
        bench.part.tell(input);
        bench.work_until(10 * kMinuteMs);
        CHECK(bench.part.state().flow_target_c == 30.0F);
    });
}

TEST_CASE("a cancelled calibration gives the user's limit back, also one that was changed meanwhile (S8)") {
    static constexpr std::uint8_t kNewLimit = 55;
    BoilerBench::run({}, [](BoilerBench& bench) {
        bench.values = kBurns;
        bench.part.tell(limited_house());
        bench.work_until(kMinuteMs);
        start_calibration(bench);
        BoilerInput changed = limited_house(2);
        changed.orders.boiler.max_modulation_percent = kNewLimit;
        bench.part.tell(changed);
        CHECK(limit_after(bench, 2) == 0);
        CHECK(bench.part.state().calibrating);
        bench.part.cancel_calibration();
        bench.part.tell(changed);
        CHECK(limit_after(bench, 2) == kNewLimit);
        CHECK_FALSE(bench.part.state().calibrating);
        CHECK(bench.part.start_calibration(bench.now_ms));
    });
}

TEST_CASE("a boiler that ignores the limit is not calibrated again before \"Reset learned values\"") {
    BoilerBench::run({}, [](BoilerBench& bench) {
        bench.values = kBurns;
        bench.part.tell(limited_house());
        bench.work_until(kMinuteMs);
        bench.values[ot3::link::data_id::kModulation] = 80U << 8U;
        start_calibration(bench);
        CHECK(limit_after(bench, 5) == kUsersLimit);
        CHECK(bench.part.state().modulation_limit_ignored);
        CHECK_FALSE(bench.part.state().calibrating);
        CHECK_FALSE(bench.part.start_calibration(bench.now_ms));
        bench.values.erase(ot3::link::data_id::kModulation);
        bench.part.forget_everything_learned();
        bench.part.tell(limited_house());
        bench.work_until(bench.now_ms + kMinuteMs);
        CHECK_FALSE(bench.part.state().modulation_limit_ignored);
        CHECK(bench.part.start_calibration(bench.now_ms));
    });
}

TEST_CASE("without an answer from the boiler the calibration does not start, and a running one ends") {
    BoilerBench::run({}, [](BoilerBench& bench) {
        bench.values = kBurns;
        bench.part.tell(limited_house());
        bench.work_until(kMinuteMs);
        start_calibration(bench);
        bench.is_silent = true;
        bench.work_until(bench.now_ms + (2 * kMinuteMs));
        CHECK_FALSE(bench.part.state().calibrating);
        CHECK_FALSE(bench.part.start_calibration(bench.now_ms));
    });
}

TEST_CASE("\"maximum modulation 0\" while pulsing lasts as long as Hybrid decides (04b, 4.5)") {
    BoilerBench::run({}, [](BoilerBench& bench) {
        constexpr float kChMaxC = 60.0F;
        bench.part.start(0, {}, {.steady_flow_c = 50.0F});
        BoilerInput mild = limited_house();  // needs far less than the boiler gives without a pause
        mild.orders.outside_c = 12.0F;
        mild.orders.room.raw_c = 20.8F;
        mild.orders.heating.ch_max_c = kChMaxC;
        const auto flow_while_pulsing = [&](BoilerInput input) {
            bench.part.tell(input);
            for (int seconds = 0; seconds < 1'200 && !bench.part.state().pulses_at_lowest_power; ++seconds) {
                bench.work_until(bench.now_ms + 1'000);
            }
            return bench.part.state().flow_target_c;
        };
        CHECK(flow_while_pulsing(mild) != kChMaxC);  // the setting is off
        CHECK_FALSE(bench.part.state().pulses_at_lowest_power);
        mild.pulses_at_lowest_power = true;
        CHECK(flow_while_pulsing(mild) == kChMaxC);
        REQUIRE(bench.part.state().pulses_at_lowest_power);
        CHECK(limit_after(bench, 1) == 0);

        mild.orders.revision = 2;
        mild.orders.heating.algorithm = Algorithm::Pid;
        bench.part.tell(mild);
        CHECK(limit_after(bench, 2) == kUsersLimit);
        CHECK_FALSE(bench.part.state().pulses_at_lowest_power);
    });
}

TEST_CASE("without an outside value the integral of Hybrid ends at the CH maximum in effect (04, 2.2 and 4.5)") {
    BoilerBench::run({}, [](BoilerBench& bench) {
        constexpr float kChMaxC = 45.0F;
        constexpr float kKp = 10.0F;
        constexpr float kTooWarmK = 0.4F;
        // No flame: with one Hybrid would hold the flow that the boiler gives without a pause.
        bench.values = {{0, 0x0302}, {25, 0x1E00}};
        BoilerInput input = cold_house(1, Algorithm::Hybrid);
        input.orders.outside_c = std::nanf("");
        input.orders.heating.ch_max_c = kChMaxC;
        input.hybrid.fallback_kp = kKp;
        bench.part.tell(input);
        bench.work_until(180 * kMinuteMs);
        CHECK(bench.part.state().flow_target_c == kChMaxC);
        input.orders.revision = 2;
        input.orders.room.raw_c = input.orders.heating.room_setpoint_c + kTooWarmK;
        bench.part.tell(input);
        bench.work_until(bench.now_ms + (10 * kMinuteMs));  // the room filter takes 5 minutes to the target
        CAPTURE(bench.part.state().flow_target_c);
        // The integral itself has fallen by 0.3 at most. If it could go up to 80, this would still be 45.
        CHECK(std::fabs(bench.part.state().flow_target_c - (kChMaxC - (kKp * kTooWarmK))) < 0.5F);
    });
}
