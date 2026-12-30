#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

#include "ot3/update/firmware_file.h"

namespace ot3::update {

/// After too many early crashes, and without another version to go to, some parts are left out for a while: Bluetooth,
/// MQTT and weather, and the network too if that does not help (design decision 68).
struct ReducedStart {
    static constexpr std::uint32_t kHourMs = 3'600'000;
    static constexpr std::uint32_t kLaterHours = 6;

    bool is_allowed = true;  ///< off: this version goes on crashing with everything, as the original does
    std::uint32_t first_wait_ms = kHourMs;                ///< until a start with everything is tried
    std::uint32_t later_wait_ms = kLaterHours * kHourMs;  ///< the same once such a try has failed
};

/// Counts crashes and watchdog restarts that come within ten minutes of the start (F08, section 5, point 9), and
/// decides whether a start is reduced. The device keeps `memory` where it survives a restart, but not a power cut. Then
/// it holds anything.
class EarlyCrashes {
public:
    static constexpr std::uint32_t kEarlyMs = 600'000;
    static constexpr std::uint32_t kTooMany = 5;
    static constexpr std::size_t kWords = 10;
    using Memory = std::array<std::uint32_t, kWords>;

    explicit EarlyCrashes(Memory& memory) : memory_(memory) {}

    /// At every start. is_crash: the restart was a crash or a watchdog, not power or a wanted restart. build: of the
    /// version that starts. What another one has left in the memory does not count.
    /// Returns how many there were in a row, and 0 as soon as a reduced start has taken care of them.
    [[nodiscard]] std::uint32_t note_start(bool is_crash, const Digest& build);
    /// After that, once it is certain that this version goes on. A version on trial is never reduced: it goes back.
    void decide(bool is_on_trial, const ReducedStart& rules);
    [[nodiscard]] bool is_reduced() const;
    /// The second step: a reduced start without the network, because one with it has crashed early too.
    [[nodiscard]] bool leaves_out_network() const;
    /// In a reduced start: what is left until the restart that tries everything again.
    [[nodiscard]] std::uint32_t wait_ms(const ReducedStart& rules) const;
    /// Once a minute in a reduced start: a crash does not begin the wait anew.
    void note_waited_minute();
    /// Right before that restart, which would otherwise count as one that the owner wants.
    void note_try();
    /// Once the version has run for kEarlyMs: it is not in a loop. A reduced start proves nothing about the parts that
    /// it leaves out.
    void note_long_run();

private:
    /// What this start is.
    enum class Kind : std::uint8_t { Full, Reduced, Try };

    [[nodiscard]] std::uint32_t seal() const;
    [[nodiscard]] Kind kind() const { return static_cast<Kind>(memory_[kKind]); }
    void set_kind(Kind next) { memory_[kKind] = static_cast<std::uint32_t>(next); }
    void forget();
    void note_crash();

    // Places in the memory
    static constexpr std::size_t kMark = 0;
    static constexpr std::size_t kBuild = 1;  ///< its first bytes
    static constexpr std::size_t kCount = 2;
    static constexpr std::size_t kIsEarly = 3;
    static constexpr std::size_t kKind = 4;
    static constexpr std::size_t kHasTryFailed = 5;
    static constexpr std::size_t kIsTryNext = 6;
    static constexpr std::size_t kLeavesOutNetwork = 7;  ///< stays through a try, for the case that it fails
    static constexpr std::size_t kWaitedMinutes = 8;
    static constexpr std::size_t kSeal = 9;  ///< tells our content from what is there after a power cut

    std::span<std::uint32_t, kWords> memory_;
};

}  // namespace ot3::update
