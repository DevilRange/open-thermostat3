#pragma once

namespace ot3::mqtt {

/// Confirmed faults of the original in the messages for Home Assistant that are corrected, each with its own switch
/// (decisions 0005 and 0006). The firmware always uses the defaults; with all of them off everything is as in the
/// original. B numbers: docs/original-bugs.md, the other ones: specs/03d-mqtt.md, section 8. Two faults have no switch:
/// B20, which would restart the thermostat, and B81, which has its switch in Deviations.
struct MqttDeviations {
    /// B49, 3d-4: a command that chooses Bluetooth keeps the address of the sensor, and is ignored if there is none.
    /// In: take_message.
    bool bluetooth_address_kept = true;

    /// B50, 3d-2: Home Assistant shows all entities as unavailable when the thermostat is gone.
    /// In: Session::last_will, Session::say_goodbye and Session::pass (the availability is retained, and sent after
    /// every connection).
    bool absence_told = true;

    /// B51, 3d-12: the entities of the pushed outside temperature have an availability of their own, not that of the
    /// pushed room temperature. In: group_in_use, used by write_availability and by the discovery.
    bool outside_has_own_group = true;

    /// B53, 3d-6: a limit that the boiler has not told does not narrow the manual setpoint, and other limits are
    /// announced as soon as they are known. In: manual_range; Session::pass.
    bool limits_announced = true;

    /// B54, 3d-7: an announcement is sent after every connection and when its text has changed, instead of all of them
    /// after every change of any setting. In: Session::pass.
    bool only_news_announced = true;

    /// B55, 3d-3: without the boiler its values are null and not empty texts. In: write_state.
    bool lost_values_are_null = true;

    /// B56, 3d-5: a maximum modulation outside 0..100 is ignored. In: take_message.
    bool modulation_range_checked = true;

    /// B57, 3d-8: the schedule is sent after every change, not only when it is switched. In: Session::pass.
    bool changed_schedule_sent = true;

    /// B59, spec 05c, 10, no. 4: the button "Turn screen OFF" is available with every off time, as the display obeys it
    /// with every one. In the original both do nothing with the off time 0. In: availability_of.
    bool screen_off_available = true;

    /// B60, 3c-8 and 3d-5: setpoints are limited to the announced range, and room limits that are the wrong way round
    /// are announced in their right order. In: take_message, and in facts_to_announce.
    bool setpoints_limited = true;

    /// B61, 3d-9: `cool` is announced as a mode while it is the current one, also without a boiler that supports it.
    /// In: facts_to_announce.
    bool current_mode_announced = true;

    /// B141, 3d-11: after a change of `mqttIdTopics` everything is heard on the new topics. In the original the pushed
    /// outside temperature stays on the old one until the restart, and `schedule` until the schedule runs again, or
    /// until the restart if it had not run before (see Recipient). In: take_message.
    bool all_topics_follow = true;

    /// B172: the entity "Fault Flags" is announced as the text that it is. The original announces it as a number, and
    /// Home Assistant then refuses each text of it. Without a fault it is unknown, not empty: an empty text would stay
    /// after a change to the original, whose number then fails until Home Assistant restarts. In: write_entity.
    bool fault_flags_are_text = true;

    /// F09, not a fault but a wish (docs/features/F09-boost-from-home-assistant.md): boost, away and vacation from
    /// Home Assistant. The original has them only on its web page. In: take_message, write_state, Session::pass, and in
    /// facts_to_announce for the switch "Boost" and the presets of the room climate.
    bool boost_from_mqtt = true;

    /// Decision 65: Home Assistant is told when the heating curve works as at 0 °C, because its outside temperature is
    /// unknown. In the original nothing shows it. In: tells_outside_fallback.
    bool outside_fallback_told = true;

    /// B183: a command that the broker had kept is ignored, because nobody knows how old it is. The original carries it
    /// out after every connection. Not the integral, which comes back this way on purpose; for the temperatures see
    /// control::Deviations::kept_values_only_at_start. In: take_message.
    bool kept_commands_ignored = true;

    /// 3d-16: the entity of the link to the boiler is available as long as the thermostat is, so it can say "off" when
    /// the boiler does not answer. In the original it then becomes unavailable itself. In: write_entity.
    bool link_state_told = true;

    /// 3d-17: the four entities of the vendor's weather service, which this firmware never asks (decision 65), are not
    /// announced but removed. In: Announcer::is_offered.
    bool vendor_weather_removed = true;
};

}  // namespace ot3::mqtt
