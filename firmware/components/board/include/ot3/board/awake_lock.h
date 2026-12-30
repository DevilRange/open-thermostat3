#pragma once

#include <esp_pm.h>

#include "ot3/board/pinned.h"

namespace ot3::board {

/// Keeps the unit out of light sleep while it is held (specs/05e, section 10). It counts: as many release() as hold().
class AwakeLock : private Pinned {
public:
    /// `name` is for the statistics of ESP-IDF and has to stay valid.
    void create(const char* name);
    void hold();
    void release();

private:
    esp_pm_lock_handle_t handle_ = nullptr;
};

}  // namespace ot3::board
