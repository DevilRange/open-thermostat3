#pragma once

#include <cstdint>
#include <deque>
#include <string>

#include "boiler.h"
#include "thermostat_port.h"
#include "truth.h"

namespace ot3::sim {

/// Numbers about a whole run, to compare two controllers. Burns for hot water do not count as burns.
struct Summary {
    double hours = 0.0;
    double too_cold_kh = 0.0;  ///< kelvin below the target x hours, in mode heat
    double too_warm_kh = 0.0;  ///< kelvin above the target x hours, in mode heat
    double mode_heat_h = 0.0;
    double lowest_room_c = 0.0;
    double highest_room_c = 0.0;
    std::uint32_t burns = 0;
    std::uint32_t short_burns = 0;  ///< less than 8 minutes
    double burn_hours = 0.0;
    double heating_hours = 0.0;  ///< in which the thermostat asked for heat
    double flow_sum_ch = 0.0;    ///< flow setpoint x hours while it asked for heat
    double gas_kwh = 0.0;
    std::uint64_t words = 0;
    std::uint64_t fingerprint = 0;  ///< of every word and state; equal runs have equal ones

    [[nodiscard]] double mean_flow_c() const { return heating_hours > 0.0 ? flow_sum_ch / heating_hours : 0.0; }
    /// Mean distance from the target in kelvin, in mode heat.
    [[nodiscard]] double mean_error_k() const {
        return mode_heat_h > 0.0 ? (too_cold_kh + too_warm_kh) / mode_heat_h : 0.0;
    }
    /// Adds another run. The fingerprint is the one of both together.
    void add(const Summary& other);
};

/// Watches one side: keeps the numbers of the whole run and the last minutes in detail.
class Recorder {
public:
    void add(const Truth& truth, const ThermostatState& state, const Boiler& boiler);

    [[nodiscard]] const Summary& summary() const { return summary_; }
    /// The last minutes as a table, one line per ten seconds.
    [[nodiscard]] std::string table() const;

private:
    struct Line {
        std::int64_t at_ms = 0;
        double air_c = 0.0;
        double outside_c = 0.0;
        double water_c = 0.0;
        bool flame = false;
        ThermostatState state;
        float target_c = 0.0F;
        std::int64_t room_silent_ms = 0;
        std::int64_t link_silent_ms = 0;
    };

    void add_room(const Truth& truth, double hours);
    void add_burner(const Truth& truth, double hours);
    void add_fingerprint(const Truth& truth, const ThermostatState& state);

    Summary summary_;
    std::deque<Line> lines_;
    std::int64_t next_line_ms_ = 0;
    std::int64_t burning_since_ms_ = -1;  // -1 = no burn for heating
};

}  // namespace ot3::sim
