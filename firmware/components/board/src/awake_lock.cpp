#include "ot3/board/awake_lock.h"

#include "ot3/board/require.h"

namespace ot3::board {

void AwakeLock::create(const char* name) {
    require(esp_pm_lock_create(ESP_PM_NO_LIGHT_SLEEP, 0, name, &handle_));
}

// A failure would mean a lock that was never created or is not held.
void AwakeLock::hold() {
    static_cast<void>(esp_pm_lock_acquire(handle_));
}

void AwakeLock::release() {
    static_cast<void>(esp_pm_lock_release(handle_));
}

}  // namespace ot3::board
