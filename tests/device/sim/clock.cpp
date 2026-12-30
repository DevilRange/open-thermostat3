// The clock of the unit. The linker puts these functions in the place of the C library's time() (--wrap).
#include <ctime>

#include "sim/board.h"
#include "sim/kernel.h"

extern "C" {
std::time_t __real_time(std::time_t* target);  // NOLINT(bugprone-reserved-identifier): the linker's name

// NOLINTNEXTLINE(bugprone-reserved-identifier): the linker's name
std::time_t __wrap_time(std::time_t* target) {
    using ot3::sim::Board;
    const auto start_s = Board::is_there() ? Board::current().clock_at_start_s() : std::nullopt;
    if (!start_s.has_value()) {
        return __real_time(target);
    }
    // Not the timer: a test may let that begin shortly before its wrap, and the time of day is the same all the same.
    constexpr double kMillisecondsPerSecond = 1'000;
    const auto now_s =
        *start_s + static_cast<std::int64_t>(ot3::sim::Kernel::current().now_ms() / kMillisecondsPerSecond);
    if (target != nullptr) {
        *target = now_s;
    }
    return now_s;
}
}
