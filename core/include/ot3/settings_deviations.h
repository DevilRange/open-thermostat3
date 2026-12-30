#pragma once

namespace ot3::settings {

/// Confirmed faults of the original in the settings that are corrected, each with its own switch (decisions 0005 and
/// 0006). The firmware always uses the defaults. Parity tests switch all of them off and then match the original.
struct SettingsDeviations {
    /// B42, 3c-2 (spec 03c, 4.1): a request that is not complete JSON changes nothing and is refused; a last comma,
    /// Python's words and, in some messages, words for a missing value are taken, see JsonReading. The original applies
    /// what stands before the break.
    bool broken_json_refused = true;

    /// Numbers that are not finite are skipped on every way in, and one that is stored counts as missing. That also
    /// holds for a number beyond the range of a float, which would become infinite when it is read: no setting has a
    /// use for one, and the control would calculate with it. Off: checked where
    /// the original does it. In: save_config, restore_backup, load_settings.
    bool finite_numbers_only = true;

    /// B12, 3a-1 and 3a-3: the manual setpoint follows CH max only if that is a limit, which is above 10, and CH min as
    /// it is stored. In the original CH max 0, "no limit", sets the manual setpoint to 0.
    bool manual_follows_real_limits = true;

    /// B21, 3a-4: a restart that was asked for saves first what waits to be saved. The original loses it.
    bool saved_before_restart = true;

    /// B22, 3a-8: a schedule that is too long for the flash storage is refused and the old one stays. The original uses
    /// it until the next restart.
    bool long_schedule_refused = true;

    /// B123: a schedule that is no JSON object, and no text that holds one, is refused and the old one stays. The
    /// original stores any value, and then no point acts any more.
    bool schedule_checked = true;

    /// B157 (docs/design-decisions.md, 53): the outcome of `/save-config` and `/save-schedule` names the fields that
    /// were left out, and `/save-sensor-config` without a mode that is known is refused. The original says only "OK".
    bool left_out_told = true;

    /// F11, A.3 (docs/design-decisions.md, 59): instead of a stored value that is_usable() refuses the default is used,
    /// and load_settings() names it. It stays in the storage until the setting is set. One that is only outside the
    /// limits of the page is used, as in the original, which uses whatever is stored. For the room setpoint see
    /// is_target_too_high().
    bool stored_values_checked = true;

    /// B111: a request with a password longer than kLongestPassword changes nothing and is refused. The original takes
    /// it, but then nobody can log in.
    bool password_length_checked = true;

    /// B23, 3a-5 and 3a-7: a restored backup does not bring an unknown mode, a password hash that is none or a sensor
    /// offset beyond 6.3 K, and without a usable hash the login counts as off. The original takes every value and may
    /// lock everybody out.
    bool backup_checked = true;

    /// B48, 3a-9: mqttTimeout is used if it is above 1000 ms, at most a minute. The original always waits
    /// 10 s.
    bool mqtt_timeout_used = true;

    /// B49, 3a-6: choosing the Bluetooth sensor without an address keeps the stored one, and is refused if there is
    /// none. The original stores the text `null` as the address.
    bool sensor_address_kept = true;

    /// The address of the Bluetooth sensor is one as the settings page sends it, or empty. The original stores any
    /// text, also with line breaks, and then never finds the sensor.
    bool sensor_address_checked = true;

    /// B85: a backup does not bring a filter factor for the room temperature that is not above 0 and at most 1. The
    /// control replaces one that is stored, see Deviations.
    bool filter_factor_checked = true;

    /// B60 with B86 (docs/design-decisions.md, 20): the room setpoint stays within RoomSpMin and RoomSpMax, also when
    /// these are changed.
    bool setpoint_follows_limits = true;

    /// B113: room limits that are equal or the wrong way round are not taken. With equal ones a touch on the ring of
    /// the screen restarts the original.
    bool room_limits_checked = true;

    /// Design decision 59 (docs/design-decisions.md): requests and backups do not bring a number that has no meaning,
    /// does not fit into its place, turns the control around or takes away its end, and a backup no room setpoint
    /// that is_target_too_high().
    bool senseless_refused = true;

    /// B165: a setting that the storage refuses, for example a long schedule when little space is left, is told and
    /// tried again (Settings::not_stored). In the original it counts as saved and is gone after the next start.
    bool failed_saves_told = true;

    /// B190: a password is stored before its switch, and "on" is not stored as long as the password is refused or none
    /// can be used. The original stores "on" alone if little space is left, and after the next start its page refuses
    /// everybody.
    bool password_before_login = true;

    /// B191: a default that the full storage refuses is stored by erasing the entry, so that a reset always works. In
    /// the original the old settings are back after the next start.
    bool refused_default_erased = true;
};

}  // namespace ot3::settings
