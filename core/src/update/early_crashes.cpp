#include "ot3/update/early_crashes.h"

#include <algorithm>
#include <bit>

namespace ot3::update {

namespace {

constexpr std::uint32_t kOurs = 0x4F543304;  ///< "OT3" and the number of this layout; 3 had no second step

[[nodiscard]] std::uint32_t first_word(const Digest& build) {
    std::array<std::uint8_t, sizeof(std::uint32_t)> bytes{};
    std::copy_n(build.begin(), bytes.size(), bytes.begin());
    return std::bit_cast<std::uint32_t>(bytes);
}

}  // namespace

std::uint32_t EarlyCrashes::seal() const {
    constexpr int kTurn = 11;
    std::uint32_t sum = 0;
    for (const std::uint32_t word : memory_.first<kSeal>()) {
        sum = std::rotl(sum, kTurn) ^ word;
    }
    return ~sum;
}

std::uint32_t EarlyCrashes::note_start(bool is_crash, const Digest& build) {
    const std::uint32_t version = first_word(build);
    const bool is_ours = memory_[kMark] == kOurs && memory_[kBuild] == version && memory_[kSeal] == seal();
    if (is_ours && is_crash) {
        if (memory_[kIsTryNext] == 1) {  // in the restart that begins the try, for example while it saves
            set_kind(Kind::Try);
        }
        note_crash();
    } else if (is_ours && memory_[kIsTryNext] == 1) {
        set_kind(Kind::Try);
    } else {
        forget();
    }
    memory_[kMark] = kOurs;
    memory_[kBuild] = version;
    memory_[kIsEarly] = 1;
    memory_[kIsTryNext] = 0;
    memory_[kSeal] = seal();
    return memory_[kCount];
}

void EarlyCrashes::note_crash() {
    switch (kind()) {
        case Kind::Full:
            memory_[kCount] = memory_[kIsEarly] == 1 ? memory_[kCount] + 1 : 0;
            return;
        case Kind::Reduced:
            if (memory_[kIsEarly] == 1) {
                memory_[kLeavesOutNetwork] = 1;
            }
            return;
        case Kind::Try:  // back to the step that worked before
            set_kind(Kind::Reduced);
            memory_[kHasTryFailed] = 1;
            memory_[kWaitedMinutes] = 0;
            return;
    }
}

void EarlyCrashes::decide(bool is_on_trial, const ReducedStart& rules) {
    if (is_on_trial || !rules.is_allowed) {
        if (kind() != Kind::Full) {
            forget();
        }
    } else if (memory_[kCount] >= kTooMany) {
        set_kind(Kind::Reduced);
        memory_[kCount] = 0;
    }
    memory_[kSeal] = seal();
}

bool EarlyCrashes::is_reduced() const {
    return kind() == Kind::Reduced;
}

bool EarlyCrashes::leaves_out_network() const {
    return is_reduced() && memory_[kLeavesOutNetwork] == 1;
}

std::uint32_t EarlyCrashes::wait_ms(const ReducedStart& rules) const {
    constexpr std::uint32_t kMinuteMs = 60'000;
    const std::uint32_t whole_ms = memory_[kHasTryFailed] == 1 ? rules.later_wait_ms : rules.first_wait_ms;
    return whole_ms - (std::min(memory_[kWaitedMinutes], whole_ms / kMinuteMs) * kMinuteMs);
}

void EarlyCrashes::note_waited_minute() {
    ++memory_[kWaitedMinutes];
    memory_[kSeal] = seal();
}

void EarlyCrashes::note_try() {
    memory_[kIsTryNext] = 1;
    memory_[kSeal] = seal();
}

void EarlyCrashes::note_long_run() {
    if (!is_reduced()) {
        forget();
    }
    memory_[kIsEarly] = 0;
    memory_[kSeal] = seal();
}

/// The crashes and what followed from them.
void EarlyCrashes::forget() {
    for (const std::size_t place : {kCount, kKind, kHasTryFailed, kIsTryNext, kLeavesOutNetwork, kWaitedMinutes}) {
        memory_[place] = 0;
    }
}

}  // namespace ot3::update
