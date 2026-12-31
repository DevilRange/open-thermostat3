#pragma once

namespace ot3 {

/// Confirmed faults of the original that we correct, one switch each (decisions 0003 and 0005). With all of them off
/// everything is as in the original (decision 0008): so run the parity tests, others switch them on one at a time.
/// B numbers: docs/original-bugs.md; tests/system/fix_notes.cpp says when each may act. The other ones: section 8 of
/// specs/01-heating-control.md for the control, section 9 of specs/02-stm32-and-opentherm.md for the link.
struct Deviations {
    // Room temperature. Those that act when it is lost follow the common order of section 8.4.

    /// B03, H3: the built-in sensor is good only after a real reading, not with 0.0.
    bool builtin_needs_reading = true;
    /// B04, H2, H4: a source without a good value for too long has failed, also if it never had one. The time starts
    /// again when the source is chosen.
    /// In: BuiltinSensor::reading (twice), ExternalSensor::reading (twice), PushedTemperature::chosen and ::reading.
    bool silent_sensor_fails = true;
    /// B05, H20: the built-in sensor is polled by the time since the last poll, so the wrap of the counter cannot stop
    /// it.
    bool builtin_poll_by_elapsed_time = true;
    /// B63, K09: exactly 85.0 from the external sensor counts as no report, unless the value before was 80 or more.
    bool power_on_value_dropped = true;
    /// B48, H16: the two fault settings of the external sensor do what the web page says.
    bool fault_settings_work = true;
    /// H12: pushed values outside -40..85 are ignored.
    bool pushed_range_checked = true;
    /// B62: the jump filter of pushed values works in kelvin, not in percent, and what it drops is a sign of life.
    /// In: PushedTemperature::is_jump and ::push.
    bool pushed_jump_in_kelvin = true;
    /// B47, K73: pushed values last as long as the web page says.
    bool pushed_lasts_longer = true;
    /// B64, H23: an expired pushed value stays expired until the next one, and time 0 has no special meaning.
    bool pushed_failure_latched = true;
    /// B184: a pushed value that the broker had kept counts only while none has come since the start, and the first one
    /// after it is not compared with it. In: PushedTemperature::push.
    bool kept_values_only_at_start = true;
    /// H12: the room filter starts again if its value is not a finite number.
    bool filter_recovers = true;
    /// B85: a filter factor that is not above 0 and at most 1 is replaced by the default. With 0 the filtered value
    /// would stand still, and a room that is too warm would be heated on.
    bool filter_factor_checked = true;
    /// F04, no fault but a feature: the built-in sensor is also read and reported while another source is chosen. Off
    /// if it causes trouble on the shared bus (docs/features/F04-report-built-in-sensor.md).
    bool builtin_always_read = true;

    // Outside temperature. The first one only together with the third, otherwise the curve goes off for good.

    /// B06, K07: a value is unknown before the first one and when it is too old.
    bool outside_expires = true;
    /// B11, H8: "no value" from the boiler is a flag, and its 0.0 counts once this boiler has sent another value, also
    /// after a restart. The original always takes 0.0 for "no sensor".
    /// In: handle_answer (ot_link.cpp), which remembers it, and has_value (outside_temperature.cpp), which uses it.
    /// Only together with B80: without it DATA-INVALID after 5.0 counts as 0.0, not as "no value".
    bool boiler_zero_is_a_value = true;
    /// B06, section 8.4: without a value the curve uses the last one for a limited time, then a substitute, with a
    /// notice. For the boiler's sensor see the next one.
    bool outside_loss_bridged = true;
    /// No fault, but our decision (docs/design-decisions.md, 1): the same when the boiler has sent a value since the
    /// start and then no longer does, so that a broken outside sensor does not end the heating. Without a value since
    /// the start the curve is off, as in the original, which also goes off at each loss. Acts only together with
    /// outside_loss_bridged.
    /// In: OutsideBridge (outside_temperature.cpp).
    bool lost_boiler_value_bridged = true;
    /// No fault, but a service that ours does not ask (docs/design-decisions.md, 65): with outside source 3, the
    /// vendor's weather service, the outside value of the boiler counts, as with source 6, and without one the curve
    /// has its substitute at once. The stored 3 stays.
    /// In: source_in_use and OutsideBridge (outside_temperature.cpp).
    bool boiler_instead_of_vendor_weather = true;
    /// B181 (docs/design-decisions.md, 71): a weather service is asked only with a key and a position. As long as one
    /// is missing the curve has its substitute at once. A new key is tried at once. In: weather::Request::from,
    /// weather::Client::want and SettingsPass::choose_outside.
    bool weather_needs_key_and_position = true;
    /// B182: a weather service that is newly chosen or has a new position is asked at once at any time. The original
    /// does not ask it from 24.9 to 49.7 days after the start.
    /// In: weather::Client::next_request.
    bool weather_asked_at_any_uptime = true;

    // Modes

    /// B02, K02: mode off does not heat because of a failed sensor.
    bool off_ignores_sensor_failure = true;
    /// B13, H2: manual mode and the fail-safe need no room value, and ID 24 is left out until there has been one. The
    /// original sends 0.0 degrees.
    /// In: Controller::run and schedule_conditions of the link.
    bool works_without_room_value = true;

    // Control pass

    /// K05, H6: when the PID, Hybrid, a lost link or a mode without heating says "off", heating is off. The original
    /// lifts their 10 degrees to chMin, so with chMin the PID and Hybrid never stop.
    /// In: FlowLimits::off_if_idle, and ::set_user_limits, where a chMin that is not a number is none.
    bool idle_is_off = true;
    /// B17, H18: a chMax of 10 or less is no limit everywhere. The original limits the boiler to 10 degrees with ID 57.
    /// In: FlowLimits::set_user_limits and ChLimitWriter.
    bool ch_max_10_is_none = true;
    /// B16, H10: new chMin and chMax reach the PID at once.
    bool bounds_follow_settings = true;
    /// H12: the on/off band does not heat if a temperature is not a number.
    bool band_off_without_number = true;
    /// B19, H5: Hybrid's call for heat ends in the pass in which Hybrid no longer decides.
    bool hybrid_call_each_pass = true;

    // Hot water

    /// B07, H21: a boost does not come back 24.9 days after its end.
    bool boost_ends_for_good = true;
    /// B82, H15: a boost never lowers the setpoint.
    bool boost_never_lowers = true;
    /// B08, H15: the day of the last legionella run is kept in more than 8 bits.
    bool legionella_day_fits = true;
    /// B147: the weekly legionella run waits until the boiler is there, and is made up the next night if it was away
    /// for the whole hour. The original counts a run that nobody has heard as done.
    bool legionella_waits_for_boiler = true;
    /// B146, D7: the hot-water setpoint is sent within the range of ID 48, if that range is believable. Any other range
    /// is not stored. The original stores all of them and looks at none.
    bool dhw_setpoint_within_range = true;

    // Integral over a restart

    /// B14, H14: the selected algorithm, not the size of the value, decides whose a stored value is.
    bool selected_algorithm_takes_integral = true;
    /// B78, H14: a message that is too old, has no time or never got a clock leaves the copy in RTC memory in play,
    /// nothing is saved while a message waits, and a steady value is published again every hour.
    /// In: IntegralStore::take_message, ::use_message, ::saving and ::publishing_is_due.
    bool stored_integral_stays_usable = true;
    /// B15, H22: saving goes on after 24.9 days of uptime.
    /// In: IntegralStore::start_is_over and ::saving.
    bool integral_saving_latched = true;
    /// B78, H14 (part of that fix): an integral that is not finite is neither saved nor published. The original never
    /// publishes one either, only our repetition every hour would, over the good value at the broker. There a first one
    /// also ends the publishing until a restart.
    bool only_finite_integral_saved = true;
    /// B155: the integral is restored and saved without a network too; only publishing needs one. The original does all
    /// of it only while Wi-Fi is connected, so hours after a restart an old copy replaces the integral that runs. Nor
    /// does a copy replace an integral that the user has set.
    /// In: IntegralStore::is_paused, which stops ::restore and ::save, and ::end_restoring.
    bool integral_kept_without_network = true;

    // OpenTherm link

    /// B01, D1: time stamps are compared by their difference. The original compares the numbers, and the link falls
    /// silent for good, or the log time hangs, when the millisecond counter wraps after 49.7 days.
    /// In: LinkAdapter, LogClock and ReceiveLock.
    bool wrap_safe_timers = true;
    /// B83, D5: once lost, the boiler stays lost until it answers. The original only looks at the time since the last
    /// answer, so a boiler that is silent for 49.7 days counts as present again for 60 s.
    /// In: BoilerPresence::update, which remembers the loss, and ::age_ms, for an answer newer than the pass.
    bool lost_until_answered = true;
    /// B10, D2: a value that stays the same is not a fault. The original quarantines the outside temperature (ID 27)
    /// and the burner starts (ID 116) for it, and never releases them.
    bool no_quarantine_for_steady_values = true;
    /// B80 and B11 (9.3 no. 6): DATA-INVALID means that there is no value. The original takes it for 0.
    bool invalid_data_is_no_value = true;
    /// B18, K15: the hot-water setpoint is not sent while hot water is off, except for a boost and to take the setpoint
    /// of a boost back.
    bool no_dhw_setpoint_while_off = true;
    /// B79, D4: when the user removes the highest flow setpoint, the boiler gets its own maximum back.
    bool restore_ch_limit = true;
    /// B145, D6: "send the modulation limit 3 times" counts the words that the boiler has heard. The original counts
    /// those that it has built, and has used them up while the boiler is silent.
    bool modulation_limit_counts_if_heard = true;
    /// B108: a modulation above 100 % is not known, so it says nothing about whether the boiler obeys the limit. The
    /// calibration has its own switch, HybridDeviations::impossible_modulation_is_unknown.
    bool impossible_modulation_proves_nothing = true;
    /// B81 (9.3 no. 7): log lines show all 8 digits of a word.
    bool full_log_words = true;
};

/// Some corrections are worse than the original as long as another fault is still there. No product may have such a
/// combination; the simulated house and the tests may. In each line: this one only with that one, and what happens
/// otherwise. It was seen in the simulated house (tests/system).
[[nodiscard]] constexpr bool allowed(const Deviations& on) {
    const auto with = [](bool fix, bool partner) { return !fix || partner; };
    return
        // B13, B02: with a sensor that has been silent since the start, mode off heats.
        with(on.works_without_room_value, on.off_ignores_sensor_failure) &&
        // B13, B47: a sender with a period of 5 minutes counts as failed 2 minutes after a start.
        with(on.works_without_room_value, on.pushed_lasts_longer) &&
        // B03, B63 and H12, B13: a sensor whose values do not count gives none at all, and manual mode never heats.
        with(on.builtin_needs_reading, on.works_without_room_value) &&
        with(on.power_on_value_dropped, on.works_without_room_value) &&
        with(on.pushed_range_checked, on.works_without_room_value) &&
        // B04, B02: mode off heats when the built-in or the external sensor falls silent.
        with(on.silent_sensor_fails, on.off_ignores_sensor_failure) &&
        // B04, B05: after the wrap of the counter the failure of a good built-in sensor never ends.
        with(on.silent_sensor_fails, on.builtin_poll_by_elapsed_time) &&
        // H12: the filter begins again only with a value that counts.
        with(on.filter_recovers, on.pushed_range_checked) &&
        // H12: the band waits for the filter to have a number again.
        with(on.band_off_without_number, on.filter_recovers) &&
        // B06: the curve goes off with the value, where the original goes on with the last one.
        with(on.outside_expires, on.outside_loss_bridged) &&
        // No. 65, B06: the same if the boiler has no value.
        with(on.boiler_instead_of_vendor_weather, on.outside_loss_bridged) &&
        // B11, B80: DATA-INVALID counts as 0 degrees outside.
        with(on.boiler_zero_is_a_value, on.invalid_data_is_no_value);
}

/// What the firmware runs with.
[[nodiscard]] constexpr Deviations firmware_deviations() {
    return {};
}
static_assert(allowed(firmware_deviations()));

}  // namespace ot3
