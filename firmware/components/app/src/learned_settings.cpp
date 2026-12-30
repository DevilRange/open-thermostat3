#include "learned_settings.h"

#include "ot3/hybrid_deviations.h"
#include "settings_mapping.h"

namespace ot3::app {

settings::Notice LearnedSettings::pass(SettingsPart& part, BoilerPart& boiler) {
    constexpr hybrid::HybridDeviations kFixes;
    settings::Settings& settings = part.values();
    // Before the values of the hour: they would be written over the new ones.
    const hybrid::LearnedChanges changes = learned_changes(settings, seen_revision_);
    if (hybrid::has_any(changes)) {
        boiler.take_over_learned(changes);
    }
    if (const auto learned = boiler.take_learned()) {
        set_learned_values(settings, *learned);
    }
    seen_revision_ = settings.revision();
    const settings::Notice notice =
        part.take_changes(kFixes.learned_values_follow_settings && changes.design_flow_c.has_value());
    if (notice.design_flow) {
        boiler.forget_learned_flow();
    }
    return notice;
}

}  // namespace ot3::app
