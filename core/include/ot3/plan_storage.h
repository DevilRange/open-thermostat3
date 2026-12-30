#pragma once

#include "ot3/storage.h"

namespace ot3::schedule {

/// The places of a hold and of the last schedule point: `original()` is the namespace `ot-hold`, `ours()` the same as
/// for the settings. The settings stand beside them, because a new target is stored together with the note that it was
/// set, see ScheduleDeviations::target_stored_at_once.
class PlanStorage : public StoragePair {
public:
    PlanStorage(Storage& holds, const StoragePair& settings)
        : StoragePair(holds, settings.ours()), settings_(settings) {}

    [[nodiscard]] const StoragePair& settings() const { return settings_; }

private:
    StoragePair settings_;
};

}  // namespace ot3::schedule
