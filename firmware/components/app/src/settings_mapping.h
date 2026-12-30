#pragma once

#include <cstdint>

#include "boiler_part.h"
#include "ot3/control_settings.h"
#include "ot3/display/dimming.h"
#include "ot3/hybrid_algorithm.h"
#include "ot3/hybrid_settings.h"
#include "ot3/settings.h"
#include "time_service.h"

namespace ot3::app {

/// The settings (specs/03a, 4.4) in the form that each part of the application wants.
[[nodiscard]] control::ControlSettings control_settings(const settings::Settings& settings);
/// The only ones that the control runs with. A reduced start (design decision 68) goes without what could be what
/// crashes: everything that came by network or radio, and burner protection.
[[nodiscard]] control::ControlSettings control_settings_for(const settings::Settings& settings, bool reduced_start);
/// Without the highest flow setpoint, which the OpenTherm task knows better.
[[nodiscard]] hybrid::Settings hybrid_settings(const settings::Settings& settings);
/// What the OpenTherm task gets directly from the settings.
[[nodiscard]] BoilerInput boiler_input(const settings::Settings& settings);
/// Stored values of 1 and less mean "nothing learned" (spec 04b, 4.1).
[[nodiscard]] hybrid::LearnedValues learned_values(const settings::Settings& settings);
/// Leaves out what is not known. The integral of the trim has its own place (KeptIntegral).
void set_learned_values(settings::Settings& settings, const hybrid::LearnedValues& values);
/// Those that were changed after the settings had this revision, as Hybrid would get them at a start.
[[nodiscard]] hybrid::LearnedChanges learned_changes(const settings::Settings& settings, std::uint32_t seen_revision);
/// "Reset learned values", without the warm-up rate of the early start, which belongs to schedule::RoomSchedule.
void clear_learned_values(settings::Settings& settings);
[[nodiscard]] display::LightSettings light_settings(const settings::Settings& settings);
/// Light sleep while the screen is off.
[[nodiscard]] bool may_sleep(const settings::Settings& settings);
[[nodiscard]] TimeSettings time_settings(const settings::Settings& settings);

}  // namespace ot3::app
