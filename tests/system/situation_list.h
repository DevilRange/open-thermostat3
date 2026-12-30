#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "calendar.h"
#include "situations.h"

namespace ot3::sim {

/// Collects situations for one heating algorithm.
class SituationList {
public:
    SituationList(Algorithm algorithm, int tick_ms) : algorithm_(algorithm), tick_ms_(tick_ms) {}

    /// A cool winter day in an average house that starts a little too cold.
    [[nodiscard]] Scenario hours(double count) const {
        constexpr std::int64_t kMorningS = 9 * 3600 + 20 * 60;  // 10:20 local time in winter
        Scenario scenario;
        scenario.start_unix_s = utc_midnight(2027, 1, 14) + kMorningS;
        scenario.duration_ms = static_cast<std::int64_t>(count * static_cast<double>(kHourMs));
        scenario.at(0, Knob::TickMs, tick_ms_).at(0, Knob::Algorithm, static_cast<double>(algorithm_));
        return scenario.at(0, Knob::RoomStartC, 19);
    }
    void add(std::string_view name, const Scenario& scenario) { list_.push_back({std::string{name}, scenario}); }
    [[nodiscard]] double algorithm() const { return static_cast<double>(algorithm_); }
    [[nodiscard]] std::vector<Situation> take() { return std::move(list_); }

private:
    Algorithm algorithm_;
    int tick_ms_;
    std::vector<Situation> list_;
};

void add_hybrid(SituationList& list);           ///< what the fixes of Hybrid are about (B70 to B74, B139)
void add_boost(SituationList& list);            ///< the weekly boost (B08, B82)
void add_hot_water_range(SituationList& list);  ///< ID 48 (B146)
void add_missed_boost(SituationList& list);     ///< no boiler in the hour of the weekly boost (B147)
void add_rare_moments(SituationList& list);     ///< what random days hardly meet (B64, K05, B19, B05, B79, B78)

}  // namespace ot3::sim
