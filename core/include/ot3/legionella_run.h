#pragma once

#include <cstdint>
#include <optional>

#include "ot3/control_settings.h"
#include "ot3/deviations.h"

namespace ot3::control {

struct LocalTime {
    bool valid;            ///< the clock is set (2017 or later)
    std::uint8_t weekday;  ///< 0 = Sunday
    std::uint8_t hour;
    std::uint16_t day_of_year;  ///< 0 = 1 January
};

/// What the boiler has said about its hot water (IDs 3, 6 and 48), and whether it is there at all.
struct HotWaterAbilities {
    bool is_lost = false;
    bool has_tank = false;
    bool setpoint_writable = false;
    std::uint8_t highest_setpoint_c = 0;
};

/// The weekly run against legionella (spec 01, 4.11). It only decides when; the link heats the water with a boost.
class LegionellaRun {
public:
    /// `RefusedByBoiler`: the run was due, but the boiler does not take 60 degrees. To be logged as a warning.
    enum class Check : std::uint8_t { Nothing, Due, RefusedByBoiler };

    /// The boost for `Check::Due`.
    static constexpr std::uint16_t kMinutes = 60;
    static constexpr std::uint8_t kSetpointC = 60;

    explicit LegionellaRun(const Deviations& deviations)
        : day_fits_(deviations.legionella_day_fits), waits_for_boiler_(deviations.legionella_waits_for_boiler) {}

    /// Any setting changed.
    void apply(const HotWaterSettings& settings);
    /// To be called in every run of the task: looks once a minute whether the weekly run is due.
    [[nodiscard]] Check check(std::uint32_t now_ms, const LocalTime& time, const HotWaterAbilities& boiler);

private:
    [[nodiscard]] bool is_due(const LocalTime& time) const;

    static constexpr std::int16_t kNever = -1;

    HotWaterSettings settings_;
    std::optional<std::uint32_t> last_check_ms_;
    std::int16_t last_day_ = kNever;  // day of the year of the last run
    bool is_owed_ = false;            // the boiler was away on the chosen day: any night will do
    bool day_fits_;
    bool waits_for_boiler_;
};

}  // namespace ot3::control
