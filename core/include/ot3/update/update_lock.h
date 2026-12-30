#pragma once

#include <atomic>
#include <cstdint>

namespace ot3::update {

/// What must never happen at the same time (F08, section 4, point 1). A wanted restart waits for File, Stm32 and
/// GoingBack; Backup and Reset are held by those who ask for a restart themselves.
enum class LockHolder : std::uint8_t { Nobody, File, Stm32, GoingBack, Backup, Reset };

/// May be used from any task.
class UpdateLock {
public:
    /// False if somebody has it, also the caller itself.
    [[nodiscard]] bool try_take(LockHolder holder) {
        LockHolder nobody = LockHolder::Nobody;
        return holder_.compare_exchange_strong(nobody, holder);
    }
    /// Only the one who has it can give it back; otherwise nothing happens.
    void release(LockHolder holder) { (void)holder_.compare_exchange_strong(holder, LockHolder::Nobody); }

    [[nodiscard]] LockHolder holder() const { return holder_.load(); }

private:
    std::atomic<LockHolder> holder_ = LockHolder::Nobody;
};

}  // namespace ot3::update
