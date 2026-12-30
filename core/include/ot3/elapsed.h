#pragma once

#include <cstdint>

namespace ot3 {

/// Milliseconds from `start_ms` to `now_ms`. Stays correct when the 32-bit counter wraps after 49.7 days,
/// for spans shorter than that. All timing goes through the functions here; never compare time stamps directly.
[[nodiscard]] std::uint32_t elapsed_ms(std::uint32_t now_ms, std::uint32_t start_ms);

/// True once at least `duration_ms` have passed since `start_ms`.
[[nodiscard]] bool has_elapsed(std::uint32_t now_ms, std::uint32_t start_ms, std::uint32_t duration_ms);

/// How far a time stamp can be ahead of `now_ms`: the watchdog ends any pass or task that hangs for 30 s.
inline constexpr std::uint32_t kLargestLeadMs = 60'000;

/// The age of something whose time stamp can be later than `now_ms`, because another task made it or a later reading of
/// the clock: 0 then, where elapsed_ms() would give 49.7 days. Something really so old is new again in the last minute
/// before the counter wraps, so whoever asks must remember that its time was over.
[[nodiscard]] std::uint32_t stamp_age_ms(std::uint32_t now_ms, std::uint32_t stamp_ms);

}  // namespace ot3
