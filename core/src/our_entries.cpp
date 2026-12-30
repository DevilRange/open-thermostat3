#include "ot3/our_entries.h"

namespace ot3 {

void erase_our_other_entries(Storage& ours) {
    ours.erase(our_entries::kSensorDifference);
    ours.erase(our_entries::kOutsideSeen);
    forget_schedule_and_hold(ours);
}

void forget_schedule_and_hold(Storage& ours) {
    ours.erase(our_entries::kHoldLeft);
    ours.erase(our_entries::kPointTime);
    ours.erase(our_entries::kPointValue);
}

}  // namespace ot3
