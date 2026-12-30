#include <algorithm>
#include <cmath>

#include "boiler.h"
#include "fix_conditions.h"
#include "fix_memory.h"
#include "flow_bounds.h"

// The "When" of B145 to B147 and B155: a boiler or a network that is away at the wrong time, and the range of ID 48.
namespace ot3::sim {

namespace {

constexpr int kBoostHour = 2;
constexpr std::int64_t kBoostMs = 65 * kMinuteMs;  // it lasts an hour, whenever in the hour it began

bool is_boost_hour(const Truth& truth) {
    const WallClock& clock = truth.input->clock;
    return truth.settings.legionella_boost && clock.valid && clock.hour == kBoostHour;
}

}  // namespace

/// In the hour of a run without a boiler, and in the same hour of the days after it until the run is made up. A few
/// minutes with the boiler there are enough for it to begin. In between nothing differs.
Condition legionella_without_boiler() {
    return [is_owed = false, lately = Lately{kBoostMs}](const Truth& truth, const ThermostatState& original) mutable {
        constexpr std::int64_t kBegunMs = 5 * kMinuteMs;
        const bool is_hour = is_boost_hour(truth);
        const bool is_day = truth.input->clock.weekday == truth.settings.legionella_weekday;
        is_owed = is_owed || (is_hour && is_day && original.link_lost);
        const bool acts = is_hour && is_owed;
        is_owed = is_owed && !(is_hour && truth.link_good_ms > kBegunMs);
        return lately.update(truth.now_ms, acts);
    };
}

/// The user's own setpoint, or that of the boost while it may run. A range that is not believable is not taken over
/// (spec 02, D7), which only matters for the boost.
Condition hot_water_out_of_range() {
    return [boost = Lately{kBoostMs}](const Truth& truth, const ThermostatState& /*original*/) mutable {
        constexpr double kBoostC = 60.0;
        const std::optional<HotWaterRange> range = hot_water_range(*truth.knobs);
        const auto own_c = static_cast<double>(truth.settings.hot_water_setpoint_c);
        const bool boosts = boost.update(truth.now_ms, is_boost_hour(truth));
        if (!range) {
            return boosts;
        }
        const bool own_is_outside = own_c < range->lowest_c || own_c > range->highest_c;
        return own_is_outside || (boosts && (kBoostC < range->lowest_c || kBoostC > range->highest_c));
    };
}

/// The house sends the modulation limit three times. Any word that was given up may have carried it; when the boiler is
/// back, each of the three turns takes one round of the slow IDs, longer with a slow boiler.
Condition words_not_answered() {
    return [until_ms = std::int64_t{-1}](const Truth& truth, const ThermostatState& /*original*/) mutable {
        constexpr std::int64_t kGivenUpMs = 2 * kSecondMs;
        constexpr int kTurns = 4;  // the one that was running, and three
        if (truth.link_silent_ms >= kGivenUpMs) {
            until_ms = truth.now_ms + slow_rounds_ms(truth, kTurns);
        }
        return truth.now_ms <= until_ms;
    };
}

/// An old copy can come back at a restart after a time without a network, or when the first network comes later than
/// the start. The last one is taken 130 s after the start and the network. Afterwards only the integral differs.
Condition integral_without_network() {
    return [starts = StartWatch{}, offline = Lately{kSecondMs}, may_differ = false, there_ms = std::int64_t{0}](
               const Truth& truth, const ThermostatState& /*original*/) mutable {
        constexpr std::int64_t kTakenMs = 150 * kSecondMs;
        const bool was_offline = offline.update(truth.now_ms, !truth.input->network);
        if (truth.running_ms <= 0) {
            return may_differ;
        }
        if (starts.update(truth)) {
            may_differ = was_offline;
            there_ms = truth.now_ms;
        }
        there_ms = truth.input->network ? there_ms : truth.now_ms;
        const bool is_new = truth.running_ms < kTakenMs;
        may_differ = (may_differ || (is_new && was_offline)) && truth.now_ms - there_ms < kTakenMs;
        return may_differ;
    };
}

}  // namespace ot3::sim
