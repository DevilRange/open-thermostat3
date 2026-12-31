#pragma once

#include <functional>

#include "thermostat_port.h"
#include "truth.h"

/// The conditions of the corrections: each is true while its fix may change something. They
/// are written from the specs, not from the code of core/, and see the side of the original.
///
/// Every call makes a new condition, because most of them remember something. They may become true a little too early,
/// by at most the time between two polls, but never too late.
namespace ot3::sim {

using Condition = std::function<bool(const Truth&, const ThermostatState&)>;

/// For faults that the simulated house cannot produce, such as a room value that is not a number: any difference is
/// a failure.
[[nodiscard]] Condition never();

// Room and outside temperature
[[nodiscard]] Condition builtin_without_reading();      ///< B03
[[nodiscard]] Condition builtin_just_chosen();          ///< F04
[[nodiscard]] Condition wired_sensor_silent();          ///< B04
[[nodiscard]] Condition builtin_after_wrap();           ///< B05
[[nodiscard]] Condition external_reports_85();          ///< B63
[[nodiscard]] Condition external_jumps();               ///< B48
[[nodiscard]] Condition pushed_out_of_range();          ///< H12
[[nodiscard]] Condition pushed_breaks_filter();         ///< H12
[[nodiscard]] Condition pushed_jumps();                 ///< B62
[[nodiscard]] Condition pushed_older_than_2_minutes();  ///< B47
[[nodiscard]] Condition pushed_failure_ends();          ///< B64: noted at counter 0, or 49.7 days ago
[[nodiscard]] Condition outside_missing();              ///< B06
[[nodiscard]] Condition boiler_value_lost();            ///< design decision 1
[[nodiscard]] Condition boiler_outside_zero();          ///< B11
[[nodiscard]] Condition vendor_weather_chosen();        ///< docs/design-decisions.md, 65
[[nodiscard]] Condition boiler_outside_steady();        ///< B10

// Modes, limits, hot water, integral, link
[[nodiscard]] Condition off_with_failed_sensor();     ///< B02
[[nodiscard]] Condition no_room_value_yet();          ///< B13
[[nodiscard]] Condition idle_with_ch_min();           ///< K05
[[nodiscard]] Condition filter_factor_unusable();     ///< B85
[[nodiscard]] Condition ch_max_is_10();               ///< B17
[[nodiscard]] Condition limits_changed();             ///< B16
[[nodiscard]] Condition hybrid_call_left_over();      ///< B19
[[nodiscard]] Condition boost_ended_24_days_ago();    ///< B07
[[nodiscard]] Condition restart_after_24_days();      ///< B15
[[nodiscard]] Condition boost_below_setpoint();       ///< B82
[[nodiscard]] Condition legionella_after_day_127();   ///< B08
[[nodiscard]] Condition small_integral_restored();    ///< B14
[[nodiscard]] Condition stored_integral_doubtful();   ///< B78
[[nodiscard]] Condition integral_without_network();   ///< B155
[[nodiscard]] Condition counter_wraps();              ///< B01
[[nodiscard]] Condition hot_water_off();              ///< B18
[[nodiscard]] Condition written_limit_removed();      ///< B79
[[nodiscard]] Condition legionella_without_boiler();  ///< B147
[[nodiscard]] Condition hot_water_out_of_range();     ///< B146
[[nodiscard]] Condition words_not_answered();         ///< B145

// Hybrid
[[nodiscard]] Condition hot_water_in_hybrid();      ///< B70, hot water interrupts a burn
[[nodiscard]] Condition hybrid_waits_long();        ///< B70, a pause without an end
[[nodiscard]] Condition burn_held_without_flame();  ///< B77c
[[nodiscard]] Condition hybrid_requests_nothing();  ///< B72
[[nodiscard]] Condition target_rises_in_hybrid();   ///< B73
[[nodiscard]] Condition hybrid_on_fallback();       ///< B74
[[nodiscard]] Condition hybrid_sees_window();       ///< B71
[[nodiscard]] Condition reach_assist_runs();        ///< B139

}  // namespace ot3::sim
