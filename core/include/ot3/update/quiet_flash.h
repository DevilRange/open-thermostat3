#pragma once

#include <atomic>

namespace ot3::update {

/// Keeps the main loop from writing to the flash while the task `OTA` has a program in it checked. ESP-IDF reads it
/// through a mapping, and up to 5.5.5 such a read can give wrong bytes while another task writes or erases (repaired
/// in 5.5.6, commit 3d76ced5bb). A good version would then count as damaged.
class QuietFlash {
public:
    /// For the main loop, before it writes. False: not now; what is due stays due.
    [[nodiscard]] bool try_begin_writing() {
        // First told, then asked. The other side does the same, so one of them sees the other.
        is_writing_ = true;
        if (is_wanted_) {
            is_writing_ = false;
            return false;
        }
        return true;
    }
    void end_writing() { is_writing_ = false; }

    /// For the task `OTA`: from now on no write begins. It waits until is_quiet().
    void ask() { is_wanted_ = true; }
    [[nodiscard]] bool is_quiet() const { return !is_writing_; }
    void release() { is_wanted_ = false; }

private:
    std::atomic<bool> is_writing_ = false;
    std::atomic<bool> is_wanted_ = false;
};

}  // namespace ot3::update
