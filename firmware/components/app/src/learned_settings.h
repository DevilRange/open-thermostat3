#pragma once

#include <cstdint>

#include "boiler_part.h"
#include "ot3/settings_watch.h"
#include "settings_part.h"

namespace ot3::app {

/// The four settings with what Hybrid has learned (spec 04b, 4.1). Its values go into them once per hour. What anybody
/// else writes into them, such as a reset or a restored backup, goes to Hybrid at once (B185). Belongs to the main
/// loop.
class LearnedSettings {
public:
    /// In every pass; it takes the changes of the settings and gives back what else has to happen. At the start
    /// BoilerPart::start() has got what was loaded.
    ///
    /// Another flow at the design temperature clears the learned curve, unless a restored backup brings both: then its
    /// learned curve counts (design decision 78). Our own hourly save is no such curve.
    [[nodiscard]] settings::Notice pass(SettingsPart& part, BoilerPart& boiler);

private:
    std::uint32_t seen_revision_ = 0;  // loading a setting is no change
};

}  // namespace ot3::app
