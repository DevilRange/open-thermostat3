#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>

#include "ot_word.h"
#include "scenario.h"

namespace ot3::sim {

constexpr double kHighestPowerW = 24000.0;

/// A boiler as its data sheet describes it. Round, usual values, not those of a certain product.
struct BoilerType {
    std::string_view name;
    double lowest_kw = 0.0;  ///< it cannot burn with less
    double wait_s = 0.0;     ///< its own waiting time after a cut-out
    double lowest_c = 0.0;   ///< lower setpoints count as this
};
inline constexpr std::array<BoilerType, 3> kBoilerTypes{{
    {"combi boiler", 5.0, 180.0, 30.0},  // what a scenario has if it says nothing
    {"boiler with a wide range", 2.5, 120.0, 25.0},
    {"old boiler, much too large", 12.0, 300.0, 40.0},
}};
/// What the boiler says about its hot-water setpoint with ID 48.
struct HotWaterRange {
    double lowest_c = 0.0;
    double highest_c = 0.0;
};
/// Empty if the thermostat must not believe it (spec 02, D7).
[[nodiscard]] std::optional<HotWaterRange> hot_water_range(const Knobs& knobs);
/// The setpoint that the boiler should get instead of the wanted one (B146).
[[nodiscard]] double within(const std::optional<HotWaterRange>& range, double wanted_c);

/// Sets the three knobs at the start.
void choose_boiler(Scenario& scenario, const BoilerType& type);

/// A gas boiler with radiators, as an OpenTherm slave. It cuts out 5 K above the setpoint, and at its lowest flame the
/// radiators settle where they give off just that power.
class Boiler {
public:
    explicit Boiler(const Knobs& knobs) { take_knobs(knobs); }

    /// Somebody has turned a knob at the boiler, or the scenario did.
    void take_knobs(const Knobs& knobs);

    /// The answer to a word of the thermostat, as it is on the line.
    [[nodiscard]] std::uint32_t answer(std::uint32_t request, std::int64_t now_ms, const Knobs& knobs,
                                       double outside_c);

    /// Somebody opens a hot tap. Hot water goes before heating.
    void draw_hot_water(std::int64_t until_ms) { tap_until_ms_ = until_ms; }

    void advance(std::int64_t now_ms, double seconds, double room_c, const Knobs& knobs);

    [[nodiscard]] double radiator_w(double room_c) const;
    /// At the sensor in the boiler. While it makes hot water, that is not the water of the radiators.
    [[nodiscard]] double flow_c() const { return radiator_flow_c() + hot_water_extra_k_; }
    [[nodiscard]] double return_c() const { return water_c_ - spread_k() / 2.0; }
    [[nodiscard]] bool flame() const { return power_w_ > 0.0; }
    [[nodiscard]] bool making_hot_water() const { return making_hot_water_; }
    [[nodiscard]] bool heating_requested() const { return heating_requested_; }
    [[nodiscard]] double requested_flow_c() const { return requested_flow_c_; }
    [[nodiscard]] double max_setpoint_c() const { return max_setpoint_c_; }  ///< ID 57, as written or its own
    [[nodiscard]] double own_max_setpoint_c() const { return knob_max_c_; }
    [[nodiscard]] double hot_water_setpoint_c() const { return hot_water_setpoint_c_; }  ///< ID 56
    [[nodiscard]] double upper_bound_c() const { return upper_bound_c_; }                ///< ID 49
    [[nodiscard]] std::uint32_t burner_starts() const { return burner_starts_; }
    [[nodiscard]] double burner_hours() const;
    [[nodiscard]] double gas_kwh() const;

private:
    [[nodiscard]] double radiator_flow_c() const { return water_c_ + spread_k() / 2.0; }
    [[nodiscard]] double spread_k() const;
    [[nodiscard]] bool wants_heating(std::int64_t now_ms, const Knobs& knobs) const;
    [[nodiscard]] double wanted_power_w(std::int64_t now_ms, const Knobs& knobs);
    [[nodiscard]] double heating_power_w(std::int64_t now_ms);

    [[nodiscard]] Word reply(const Word& request, const Knobs& knobs, double outside_c);
    [[nodiscard]] bool accept_write(const Word& request, const Knobs& knobs);
    [[nodiscard]] std::optional<std::uint16_t> read(std::uint8_t id, const Knobs& knobs) const;
    [[nodiscard]] std::optional<std::uint16_t> read_optional(std::uint8_t id, const Knobs& knobs) const;
    [[nodiscard]] static Word outside_reply(const Knobs& knobs, double outside_c);
    [[nodiscard]] std::uint8_t status_bits(const Knobs& knobs) const;

    // what the thermostat asked for
    bool heating_requested_ = false;
    bool hot_water_requested_ = false;
    std::int64_t last_status_ms_ = 0;
    double requested_flow_c_ = 0.0;
    double max_modulation_ = 1.0;
    double hot_water_setpoint_c_ = 55.0;
    double lowest_setpoint_c_ = 0.0;
    double lowest_power_w_ = 0.0;
    std::int64_t rest_ms_ = 0;

    // own settings
    double knob_max_c_ = 0.0;
    double max_setpoint_c_ = 0.0;
    double upper_bound_c_ = 0.0;

    // state
    double water_c_ = 25.0;
    double hot_water_extra_k_ = 0.0;  // how much warmer the pipe in the boiler is than the radiators, from hot water
    double power_w_ = 0.0;
    bool making_hot_water_ = false;
    bool heating_active_ = false;
    std::int64_t tap_until_ms_ = 0;
    std::int64_t rest_until_ms_ = 0;
    std::uint32_t burner_starts_ = 0;
    double burner_s_ = 0.0;
    double gas_j_ = 0.0;
};

}  // namespace ot3::sim
