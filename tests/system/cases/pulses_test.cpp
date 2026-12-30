#include "pulses.h"

#include <doctest/doctest.h>

#include "explained.h"
#include "thermostat_port.h"
#include "truth.h"

namespace ot3::sim {
namespace {

constexpr std::int64_t kTickMs = 1000;

/// Both pulse with a period of 20 minutes, half a period apart, each for its share of the time. For 12 hours.
bool gets_too_far(double left_share, double right_share, double expected_more) {
    constexpr std::int64_t kPeriodMs = 20 * kMinuteMs;
    HeatingBalance balance;
    bool found = false;
    for (std::int64_t now_ms = 0; now_ms < 12 * kHourMs; now_ms += kTickMs) {
        const auto heats = [now_ms](std::int64_t shift_ms, double share) {
            return static_cast<double>((now_ms + shift_ms) % kPeriodMs) < share * static_cast<double>(kPeriodMs);
        };
        found =
            balance.update(kTickMs, heats(0, left_share), heats(kPeriodMs / 2, right_share), expected_more) || found;
    }
    return found;
}

TEST_CASE("heating at other times evens out, and only the expected difference is allowed") {
    CHECK_FALSE(gets_too_far(0.4, 0.4, 0.0));
    CHECK(gets_too_far(0.5, 0.2, 0.0));
    CHECK_FALSE(gets_too_far(0.5, 0.2, 0.3));
    CHECK(gets_too_far(0.5, 0.2, -0.3));
    CHECK(gets_too_far(0.2, 0.5, 0.0));
    CHECK_FALSE(gets_too_far(0.2, 0.5, -0.3));
    CHECK(gets_too_far(0.4, 0.4, 0.3));
}

TEST_CASE("waiting for the burner is no heating, but only for the length of one pulse") {
    Truth truth;
    truth.tick_ms = kTickMs;
    ThermostatState state;
    state.heating = true;
    state.hybrid_phase = HybridPhase::Pulses;
    // Curve and steady water of a mild day, so that it heats for a part of the time.
    truth.settings.room_setpoint_c = 21.0F;
    state.room_c = 21.0F;
    state.hybrid.design_flow_c = 55.0F;
    state.hybrid.outside_short_c = 10.0F;
    state.hybrid.steady_flow_c = 50.0F;
    const double on_s = pulse_times(truth, state).on_s;
    REQUIRE(on_s > 10);
    PulsingBurner burner;
    double waited_s = 0.0;
    while (waited_s < 2 * on_s && !burner.heats(truth, state)) {
        waited_s += 1.0;
    }
    CHECK(waited_s == doctest::Approx(on_s).epsilon(0.02));

    PulsingBurner lights;
    CHECK_FALSE(lights.heats(truth, state));
    truth.flame = true;
    CHECK(lights.heats(truth, state));
    truth.flame = false;  // it may go out again within the pulse
    CHECK(lights.heats(truth, state));
    state.heating = false;
    CHECK_FALSE(lights.heats(truth, state));
}

}  // namespace
}  // namespace ot3::sim
