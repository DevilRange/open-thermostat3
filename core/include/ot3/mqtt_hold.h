#pragma once

#include <optional>
#include <string_view>

#include "ot3/hold.h"
#include "ot3/mqtt_announcement.h"
#include "ot3/mqtt_live.h"
#include "ot3/mqtt_text.h"
#include "ot3/mqtt_topics.h"
#include "ot3/schedule_deviations.h"
#include "ot3/settings_refusal.h"

/// Boost, away and vacation from Home Assistant (docs/features/F09-boost-from-home-assistant.md): the switch "Boost",
/// the presets of the room climate, and a command for automations with values of their own.
namespace ot3::mqtt {

/// What a command wants.
struct WantedHold {
    settings::Refusal refusal = settings::Refusal::None;
    std::optional<schedule::HoldRequest> request;  ///< nothing if everything stays as it is
    bool ends_only_a_boost = false;                ///< the request ends the hold, but only if that is a boost
};

/// `command`: Boost (`on`, `off`), Preset (`boost`, `away`, `vacation`, `none`) or Hold (as `/hold`, spec 03c, 4.4).
/// The presets are the buttons of the page, with its temperatures; Hold has the usual ones of `/hold`, but a vacation
/// has at least the 10 degrees of the page (docs/design-decisions.md, 84). `frost_protection_c`: the setting
/// `frostTemp`. Without a temperature and a time of its own a command for the hold that is running changes nothing, so
/// an automation that repeats it does not put off the end. A command that ends a hold is always passed on, whatever
/// `running` says: the end must not get lost. The switch only ends a boost; whether one is running is decided by who
/// carries it out.
[[nodiscard]] WantedHold read_hold_command(Incoming command, std::string_view payload, schedule::HoldMode running,
                                           float frost_protection_c, const schedule::ScheduleDeviations& fixes);

/// Adds the hold to the state message, with the names of the web page's messages (spec 03c, 4.7). All three are always
/// there, because Home Assistant logs a warning for a missing one.
void write_hold(JsonWriter& json, const HoldReport& hold);

/// Adds the presets to the announcement of the room climate.
void write_presets(Announcement& out);
void write_boost_switch(Announcement& out);

}  // namespace ot3::mqtt
