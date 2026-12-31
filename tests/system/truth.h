#pragma once

#include <cstdint>
#include <limits>
#include <optional>
#include <span>

#include "scenario.h"
#include "sensors.h"
#include "thermostat_port.h"

namespace ot3::sim {

constexpr double kAssumedLimitC = 80.0;  ///< highest flow setpoint as long as the boiler has not told its limits

/// Longer than any run: "always" for a duration.
inline constexpr std::int64_t kForeverMs = std::numeric_limits<std::int64_t>::max() / 4;

/// What really arrived from one source of a temperature since the thermostat started or chose it.
struct SourceTruth {
    bool has_value = false;
    bool pending = false;        ///< nothing has arrived since this source was chosen
    double value_c = 0.0;        ///< the last one that arrived
    std::int64_t good_ms = 0;    ///< right values have come without a gap for so long; 0 = not now
    std::int64_t silent_ms = 0;  ///< since the last value of any kind, or since the start or the choice
    std::int64_t period_ms = 0;  ///< usual time between two values
    std::int64_t limit_ms = 0;   ///< silence after which the source has failed (spec 01, 8.4)
};

/// Follows one source for SourceTruth.
class SourceWatch {
public:
    /// The thermostat has started, or has chosen this source.
    void restart(std::int64_t now_ms) { *this = SourceWatch{now_ms}; }
    void arrived(std::int64_t now_ms, const Reading& reading);
    /// In every tick. A gap longer than `allowed_gap_ms` ends "good".
    void update(std::int64_t now_ms, std::int64_t allowed_gap_ms);

    [[nodiscard]] SourceTruth truth(std::int64_t now_ms) const;

    SourceWatch() = default;

private:
    explicit SourceWatch(std::int64_t now_ms) : last_ms_(now_ms) {}

    bool has_value_ = false;
    double value_c_ = 0.0;
    std::int64_t last_ms_ = 0;
    std::int64_t good_since_ms_ = -1;  // -1 = not good
};

struct Temperatures {
    double lowest_c = 0.0;
    double highest_c = 0.0;
};

/// What the simulated world knows for certain at the end of a tick. Rules compare the thermostat with it.
struct Truth {
    std::int64_t now_ms = 0;
    std::int64_t tick_ms = 0;
    std::int64_t running_ms = 0;  ///< since the start of the thermostat; 0 = it is off or starting
    UserSettings settings;
    std::int64_t settings_age_ms = 0;  ///< since the last change of any setting

    SourceTruth room;         ///< the chosen source
    bool room_known = false;  ///< any source gave a right or wrong value since the start
    /// Of all values, right or wrong, that the room filter may still remember; empty if there was none.
    std::optional<Temperatures> room_lately;
    SourceTruth outside;         ///< the chosen source
    bool outside_known = false;  ///< the chosen or an earlier source gave a value since the start
    /// The last value that counted was the boiler's; how long it has been gone. 0 while there is one.
    bool outside_is_of_boiler = false;
    std::int64_t boiler_outside_gone_ms = 0;
    std::optional<Temperatures> outside_lately;  ///< of the last two periods of the source

    std::int64_t link_silent_ms = 0;  ///< since the last valid answer that reached the thermostat, or its start
    std::int64_t link_good_ms = 0;    ///< answers have come without an interruption for so long

    double highest_flow_c = 0.0;         ///< lowest of the user's maximum and the limits that the boiler tells
    double highest_flow_lately_c = 0.0;  ///< the highest that this was while the thermostat may still use old limits
    std::int64_t limits_age_ms = 0;      ///< since it changed, or since the start

    std::span<const std::uint32_t> words;  ///< that the thermostat has sent in this tick

    double air_c = 0.0;
    double outside_c = 0.0;
    double water_c = 0.0;
    double return_c = 0.0;
    bool flame = false;
    bool hot_water = false;  ///< the boiler heats tap water now
    bool window_open = false;
    double boiler_hot_water_c = 0.0;  ///< setpoint that the boiler keeps, from ID 56

    const StepInput* input = nullptr;  ///< what the thermostat got in this tick
    const Knobs* knobs = nullptr;
};

}  // namespace ot3::sim
