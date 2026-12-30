#pragma once

#include <string_view>

#include "ot3/ot_boiler.h"

/// What the thermostat shows as being done now, for Home Assistant, the web page and the screen (spec 03d, 4.3): `off`,
/// `idle`, `heating` or `cooling`. Empty while the boiler is lost, except for `off`.
namespace ot3 {

struct LinkNow {
    bool boiler_lost;        ///< link::BoilerPresence::is_lost()
    bool cooling_requested;  ///< the bit for cooling in the last status word that we sent
};

/// For the rooms. `mode`: setting `chMode`. A boiler that has heating on but no flame is idle.
[[nodiscard]] std::string_view heating_action(std::string_view mode, const link::BoilerModel& boiler,
                                              const LinkNow& now);

/// For the hot water, which needs no flame. `mode`: setting `dhwMode`.
[[nodiscard]] std::string_view hot_water_action(std::string_view mode, const link::BoilerModel& boiler,
                                                const LinkNow& now);

}  // namespace ot3
