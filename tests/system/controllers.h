#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "simulation.h"
#include "stand_in.h"

namespace ot3::sim {

/// The simple controller, with one planted fault or with some of its fixes off.
[[nodiscard]] MakeThermostat stand_in(const StandInOptions& options = {});

/// The controllers that a program can be started with: "core" is ours with all fixes, "original" is ours with all fixes
/// off, "stand-in" the simple one, "stand-in: heats when off" the same with one planted fault.
[[nodiscard]] std::optional<MakeThermostat> controller_by_name(std::string_view name);

/// All names, one per line.
[[nodiscard]] std::string controller_names();

}  // namespace ot3::sim
