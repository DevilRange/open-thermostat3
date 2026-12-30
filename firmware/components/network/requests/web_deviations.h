#pragma once

#include "ot3/schedule_deviations.h"
#include "ot3/settings_deviations.h"

namespace ot3::network {

/// Confirmed faults of the original in the web requests that are corrected, each with its own switch (decisions 0005
/// and 0006; spec 03c, 8). The firmware always uses the defaults. Parity tests switch all of them off and then match
/// the original.
struct WebDeviations {
    /// B43, 3c-1: errors of the request are answered with 400. The original answers 500.
    bool request_errors_are_400 = true;

    /// Design decision 30: a wrong password that is one of the last 4 different wrong ones does not count towards the
    /// lock, because whoever guesses never tries the same one twice. Off: each one counts.
    bool repeated_wrong_password_is_free = true;

    /// B40, 3c-4: `ierr` in `/api/set` and `/pid-ierr` sets the integral to the value sent. The original takes a
    /// variable that was never set; with the switch off nothing is set.
    bool sent_integral_counts = true;
    /// B41, 3c-3: `outsideTemp` in `/api/set` is used like the value by MQTT. The original throws it away.
    bool sent_outside_counts = true;
    /// Spec 03c, 4.5: a bad field in `/api/set` does not keep the others from being used.
    bool bad_field_stops_no_other = true;

    /// Decision 32: `sensorState` is `WARNING` if an `/api/set` was refused and no room value has been taken since. In
    /// the original a sender with a mistake shows only after 16 minutes, as a failed sensor.
    bool refused_value_warns = true;

    /// B60, 3c-8: `c_target` and `w_target` are limited to the range that the page gets.
    bool targets_limited = true;

    /// Among them B111: every password that can be set can also be used for the login and as Bearer. The original
    /// takes a login of at most 256 bytes and a Bearer of at most 152.
    settings::SettingsDeviations settings;
    schedule::ScheduleDeviations schedule;
};

}  // namespace ot3::network
