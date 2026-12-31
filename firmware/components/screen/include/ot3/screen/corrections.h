#pragma once

namespace ot3::screen {

// Faults of the original 3.0.0 that these pages can leave out, one switch each. The numbers are those of
// docs/original-bugs.md. All on is what the thermostat uses; all off is for the comparison with the original.
struct Corrections {
    bool whole_network_name = true;  // B24: a network name is stored whole, not cut to 19 bytes
    // B67, B132: an address is stored when it is tapped in the list, not by the menu button, tapped or not. The field
    // shows the stored one, not the line with a certain number.
    bool sensor_stored_at_choice = true;
    // B140: a new scan never changes the network in the field. If it was not found, it stays as the first line.
    bool network_choice_kept = true;
    bool wifi_trouble_shown = true;  // B168, decision 61: a line says why there is no connection, if that is certain
    bool wifi_name_required = true;  // B170, decision 62: "OK" without a chosen network changes nothing
    bool wifi_password_required = true;  // B171, decision 63: nor without a password for a network that needs one
    bool wifi_result_awaited = true;   // B167, decision 61: "updated" and the restart only after the network is stored
    bool foreign_target_kept = true;   // B86: a target from elsewhere is shown as it is and never stored again
    bool lowest_target_shown = true;   // B88: also right after a start, instead of 00.0°C
    bool packet_loss_shown = true;     // B89
    bool unknown_as_dashes = true;     // decision 74: a temperature that is not known is "--°C", not "nan°C"
    bool water_activity_shown = true;  // B114: "Off", "Heating" or "Idle" instead of always "Heating"
    bool no_step_after_repeat = true;  // B115: lifting the finger after a held "-" or "+" adds no step
    bool long_status_scrolls = true;   // B116: a status line that is too long for the screen moves
    // B178, decision 69: "--:--" and "-- °C" for a point without a time or a number, instead of "Text" and "null °C"
    bool incomplete_points_marked = true;
    // Decision 82: a button that erases asks first and acts at the second tap; the one that only restarts says so
    bool erasing_asks_first = true;
    // B58: the touch that wakes the dark display presses nothing. Used by the display component, not by the pages.
    bool waking_touch_presses_nothing = true;
};

inline constexpr Corrections kAsTheOriginal{
    .whole_network_name = false,
    .sensor_stored_at_choice = false,
    .network_choice_kept = false,
    .wifi_trouble_shown = false,
    .wifi_name_required = false,
    .wifi_password_required = false,
    .wifi_result_awaited = false,
    .foreign_target_kept = false,
    .lowest_target_shown = false,
    .packet_loss_shown = false,
    .unknown_as_dashes = false,
    .water_activity_shown = false,
    .no_step_after_repeat = false,
    .long_status_scrolls = false,
    .incomplete_points_marked = false,
    .erasing_asks_first = false,
    .waking_touch_presses_nothing = false,
};

}  // namespace ot3::screen
