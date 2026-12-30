#pragma once

namespace ot3::sensors {

/// Confirmed faults of the original that the Bluetooth thermometer corrects, each with its own switch (decisions 0003
/// and 0005). The firmware always uses the defaults. With all of them off it behaves as the original. B numbers:
/// docs/original-bugs.md.
struct SensorDeviations {
    /// B117 (spec 05b, 7.5): a thermometer that has failed stays failed until its next value. In the original it is
    /// good again for its age limit after 49.7 days of silence, with the old value.
    bool failure_lasts_until_value = true;

    /// B118 (spec 05b, 3): a thermometer that gives no value within 180 s of being chosen has failed, also one without
    /// a valid address. The original never reports it.
    bool silence_from_start_fails = true;

    /// B119 (spec 05b, 7.5): a read is due at once if none is planned. The original compares with an old or empty time,
    /// which can keep it from reading for up to 24.8 days.
    bool unplanned_read_is_due = true;

    /// B161 (docs/features/F12-more-thermometers.md, rule 4): a thermometer that has only repeated itself for 30
    /// minutes has failed. In the original every packet renews the age, also if nothing in it has changed.
    bool repeating_thermometer_fails = true;

    /// B162 (F12): 0.00 degrees together with 0 % humidity is no value but a sensor chip that does not answer. The
    /// original heats for it.
    bool empty_value_is_none = true;

    /// Design decision 76 (docs/design-decisions.md): a temperature outside -40 to 85 degrees is no value, by packet
    /// and by connection. Off: every value counts.
    bool ble_range_checked = true;

    /// B163 (F12): packets in the format BTHome v2 without encryption are read, too. The original does not know them.
    bool reads_bthome = true;
};

}  // namespace ot3::sensors
