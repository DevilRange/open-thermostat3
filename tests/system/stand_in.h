#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

#include "stand_in_link.h"
#include "thermostat_port.h"

namespace ot3::sim {

/// Faults to plant in the stand-in, one for each way to break a rule.
enum class Mistake : std::uint8_t {
    None,
    HeatsWhenOff,          ///< mode off with a failed sensor heats, as K02 of the original
    SetpointAboveMaximum,  ///< the user's maximum is not looked at
    SetpointNotANumber,    ///< a missing outside value goes through as NaN
    HeatingWithoutSetpoint,
    SensorLossIgnored,   ///< the last value counts for ever, as H4
    FailureNeverEnds,    ///< the sensor is back, but the failure state stays
    ManualNeedsRoom,     ///< manual mode waits for a room value, as H2
    LinkLossIgnored,     ///< heating stays on without a boiler
    OutsideLossIgnored,  ///< the curve uses the last outside value for ever, as K07
    CurveGivesUp,        ///< no outside value from the network: no heating, as the fix B06 alone
    LockoutNeverEnds,    ///< as K20
    LinkStopsAtWrap,     ///< time stamps are compared directly, as D1
    LinkStopsAfterRestart,
    HeatingBitStuck,       ///< ID 0 tells the first request for ever
    ColdRoomIgnored,       ///< the integral winds down without a limit, so a cold room waits for hours
    WarmRoomIgnored,       ///< the lowest setpoint is never "off", as K05
    ZeroAtTheStart,        ///< 0.0 counts as a good value before the first reading, as H3
    HotWaterRangeIgnored,  ///< the range of ID 48 is not looked at, as B146
    Count,
};

[[nodiscard]] std::string_view name_of(Mistake mistake);

struct StandInOptions {
    Mistake mistake = Mistake::None;
    /// Stands for one fix (B47): how long a pushed value counts. The original has 2 minutes.
    bool pushed_values_last_16_minutes = true;
    /// The "fix" above also changes something else: the comparison must find that.
    bool fix_has_side_effect = false;
    /// The "fix" above leaves a trace that never goes away.
    bool fix_leaves_trace = false;
};

/// A deliberately simple thermostat, right in what the rules ask for, but no copy of the original. It only exists to
/// test the simulation without the real core.
class StandIn final : public Thermostat {
public:
    explicit StandIn(const StandInOptions& options);

    void start(StartReason reason, const StepInput& first) override;
    void step(const StepInput& input, std::vector<std::uint8_t>& to_stm32) override;
    [[nodiscard]] ThermostatState state() const override;

private:
    /// A value from somewhere with its age.
    struct Source {
        std::optional<float> value_c;
        std::uint32_t since_ms = 0;  ///< of the value; without one: since when it has been waited for
        std::uint32_t taken_ms = 0;  ///< when the value was last replaced; a source may be looked at less often
    };

    /// Everything that a restart erases.
    struct Memory {
        std::array<Source, 4> room;
        Source outside;
        RoomSource room_source = RoomSource::Builtin;
        OutsideSource outside_source = OutsideSource::BoilerDefault;
        std::optional<float> last_room_c;
        std::optional<float> filtered_c;
        std::optional<float> last_outside_c;
        std::uint32_t last_outside_ms = 0;
        bool last_is_of_boiler = false;
        bool room_failed = false;
        std::optional<std::uint32_t> last_control_ms;
        bool band_heats = false;
        std::optional<std::uint32_t> locked_since_ms;
        float integral_c = 30.0F;
        float flow_c = static_cast<float>(kIdleFlowC);
        bool heating = false;
    };

    void take_readings(const StepInput& input);
    void choose_sources(const StepInput& input);
    void update_room(const StepInput& input);
    void update_outside(const StepInput& input);
    [[nodiscard]] std::uint32_t room_limit_ms() const;
    [[nodiscard]] std::optional<float> curve_outside(const StepInput& input) const;

    void control(const StepInput& input);
    [[nodiscard]] float wanted_flow(const StepInput& input);
    [[nodiscard]] float flow_without_room(const UserSettings& settings) const;
    [[nodiscard]] float algorithm_flow(const StepInput& input);
    [[nodiscard]] float off() const;
    [[nodiscard]] float pid_flow(const UserSettings& settings);
    [[nodiscard]] float band_flow(const StepInput& input, std::optional<float> outside_c);
    void end_lock(std::uint32_t now_ms);  ///< by the clock, in every mode
    [[nodiscard]] float limited(float wanted_c, const UserSettings& settings) const;
    [[nodiscard]] float highest_flow(const UserSettings& settings) const;
    [[nodiscard]] static float lowest_flow(const UserSettings& settings);

    [[nodiscard]] bool has(Mistake mistake) const { return options_.mistake == mistake; }

    StandInOptions options_;
    Memory memory_;
    StandInLink link_;
    float saved_integral_c_ = 30.0F;  // RTC memory
    bool trace_ = false;              // see StandInOptions::fix_leaves_trace
};

}  // namespace ot3::sim
