#pragma once

namespace ot3::hybrid {

/// Confirmed faults of the original's Hybrid algorithm that we correct (decisions 0003 and 0005). All are on in the
/// firmware; with all of them off the module does exactly what the original does. B numbers: docs/original-bugs.md,
/// when each may act: tests/system/fix_notes.cpp. H numbers: spec 04, section 10; S numbers: spec 04b,
/// section 5. Kept as in the original: B77e, a boiler limited to 60 degrees counts as a heat pump.
struct HybridDeviations {
    // Governor

    /// B70, H1 (a) and (c): hot water that interrupts a burn does not make it a short one, and the degree-minutes stand
    /// still meanwhile. Only together with `burn_hold_needs_flame`, otherwise the setpoint follows the hot water.
    /// In: BurnTracker::step and Governor::update_degree_minutes, both by BurnTracker::hot_water_interrupts.
    bool hot_water_is_no_short_burn = true;
    /// B70, H1 (d): the pause after a short burn ends after three times its shortest length, whatever the
    /// degree-minutes are.
    bool pause_has_a_maximum = true;
    /// B77c, H1 (b) and H9: the burn hold ends when the flame is out.
    bool burn_hold_needs_flame = true;

    // Demand

    /// B72, H3 and H5, design decision 56: while no heat is requested the integral of the trim falls to 0 at the lowest
    /// after a lower target, until the room has come down to it, and while an open window or the heating limit holds
    /// the demand back. With heating switched off it stands still. Only together with `reach_assist_is_temporary`.
    bool trim_waits_without_request = true;
    /// B73, H4: a higher target does not lower the integral of the trim. Only together with
    /// `reach_assist_is_temporary`: the trim is then at its limit in every cold morning, which starts the reach assist.
    bool rise_keeps_trim = true;
    /// B74, H6: the integral of the fallback stands still for hot water, in the pause after a short burn and after a
    /// new target, like the one of the trim.
    bool fallback_integral_holds = true;

    // Outside temperature

    /// B186: without an outside value there is no heating limit. The original keeps the one of the last value, so that
    /// a room can stay 1 K too cold for ever. When a value comes back, the mean for the limit follows it at once. In:
    /// OutsideFilter::mean_for_limit_c and ::update.
    bool limit_needs_outside = true;
    /// B187: a value that was lost does not count again 49.7 days later, when the millisecond counter has started anew.
    bool lost_outside_stays_lost = true;

    // Open window

    /// B71, H2 (a): only a fall of the room temperature by 0.5 K is an open window, not one by 0.1 K.
    bool window_needs_real_drop = true;
    /// B71, H2 (b): no open window in the first 5 minutes with another room sensor, and a pause that runs then ends:
    /// a window that is still open is found again.
    bool window_waits_after_new_sensor = true;

    /// B76, H8: a defrost or an open window that has ended does not come back 24.9 days later.
    /// In: Algorithm::step and Algorithm::skip, both by Algorithm::clear_ended_times.
    bool end_times_are_cleared = true;

    // Statistics

    /// B75, H7: the values for 24 hours forget what is older.
    bool statistics_cover_24_hours = true;
    /// B75, H7: a burn that hot water interrupts counts once.
    bool hot_water_does_not_split_burns = true;

    // Learned values

    /// B139, design decision 41: the reach assist raises the curve for a time only and does not change what is learned.
    /// The original adds up to 6 K an hour to the learned flow and takes back 1 K a night. The temporary assist also
    /// works while the boiler pulses. It belongs together with
    /// `trim_waits_without_request` and `rise_keeps_trim`; without these two the assist hardly ever runs.
    bool reach_assist_is_temporary = true;
    /// B77a, S6: "Reset learned values" also forgets the two flow temperatures and the hours.
    bool reset_forgets_everything = true;
    /// B77b, S5: restoring sets the hours with heat requested. The original adds them, so an edited curve doubles them.
    bool restore_sets_hours = true;

    /// B185: a learned value that is changed in the settings, by a reset or a restored backup, counts at once. The
    /// original goes on with the old one and writes it back within the hour. The early start has a switch of the same
    /// name (ScheduleDeviations).
    bool learned_values_follow_settings = true;

    /// F01, no. 6: in the first 5 minutes with another room sensor nothing is learned, neither from the night nor from
    /// a burn, and the reach assist waits. In: CurveLearner::step and BurnTracker::learn.
    bool learning_waits_after_new_sensor = true;

    // Calibration of the lowest power, and "maximum modulation 0" while pulsing

    /// B77f, S8: a modulation limit that the user stores meanwhile acts afterwards. The original spoils the calibration
    /// with it, or forgets it.
    bool new_limit_waits = true;
    /// B107: only a flame for heating counts during the calibration, not one for hot water.
    bool calibration_needs_heating_flame = true;
    /// B108: a modulation above 100 % is not known, as in `boiler_sample`. The link's health check
    /// has its own switch, Deviations::impossible_modulation_proves_nothing.
    bool impossible_modulation_is_unknown = true;
    /// B109: both stay below the highest flow temperature of the emitters.
    /// In: LowPower::calibration_flow_c and ::pulse_flow_c, both by LowPower::below_cap.
    bool low_power_respects_cap = true;
};

/// As ot3::allowed for the other switches: no product may have these fixes without their partner.
[[nodiscard]] constexpr bool allowed(const HybridDeviations& on) {
    const auto with = [](bool fix, bool partner) { return !fix || partner; };
    return
        // B70, B77c: the burn hold goes on during hot water, so the setpoint follows the temperature of the hot water.
        with(on.hot_water_is_no_short_burn, on.burn_hold_needs_flame) &&
        // B72, B139 and B73, B139: every cold morning raises the learned flow, up to 85 degrees, and it stays there.
        with(on.trim_waits_without_request, on.reach_assist_is_temporary) &&
        with(on.rise_keeps_trim, on.reach_assist_is_temporary) &&
        // B139, B72 and B139, B73: the assist hardly ever runs, so a house with small radiators stays colder.
        with(on.reach_assist_is_temporary, on.trim_waits_without_request) &&
        with(on.reach_assist_is_temporary, on.rise_keeps_trim);
}
static_assert(allowed(HybridDeviations{}));

}  // namespace ot3::hybrid
