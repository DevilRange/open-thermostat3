#pragma once

#include <atomic>
#include <cstdint>

/// FreeRTOS and the UART on real threads that run at the same time, for ThreadSanitizer (threads_test.cpp). Their order
/// is left to chance; what they do has to be right in any order. sim/ is the other one: one task at a time, always the
/// same.
namespace ot3::threads {

/// Time runs 50 times faster than in reality: a tick of 1 ms lasts 20 us.
inline constexpr std::int64_t kSpeed = 50;

/// Ends the tasks at their next wait and waits for them. Forgets the pins and the UART.
void stop_all();

/// Locks against light sleep that are held now, all together.
[[nodiscard]] int awake_locks_held();
/// One of them since the start: then one hold is left over, and the unit does not sleep again.
[[nodiscard]] bool an_awake_lock_was_held_twice();

/// The other end of the UART. Each byte raises the interrupt of the pin first, as its start bit does.
[[nodiscard]] std::uint32_t questions_to_stm32();
void stm32_sends(const void* bytes, std::uint32_t size);

}  // namespace ot3::threads
