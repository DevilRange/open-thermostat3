#include "ot3/integral_store.h"

#include <cmath>
#include <limits>

#include "ot3/deadline.h"
#include "ot3/elapsed.h"

namespace ot3::control {

namespace {

// Spec 01, 4.12.
constexpr std::uint32_t kStartMs = 10'000;
constexpr std::uint32_t kClockWaitMs = 120'000;
constexpr std::uint32_t kLargestAgeS = 43'200;
constexpr std::uint32_t kClockSetAfterS = 1'735'689'600;  // 2025-01-01

IntegralOwner owner_by_setting(Algorithm selected) {
    return selected == Algorithm::Hybrid ? IntegralOwner::HybridTrim : IntegralOwner::Pid;
}

}  // namespace

float integral_after_start(RestartCause cause, float rtc_memory) {
    const bool kept = cause == RestartCause::Software || cause == RestartCause::TaskWatchdog;
    return kept ? rtc_memory : 0.0F;
}

float integral_to_store(Algorithm algorithm_in_use, float pid_integral, float hybrid_trim) {
    return algorithm_in_use == Algorithm::Hybrid ? hybrid_trim : pid_integral;
}

IntegralOwner owner_by_size(float value) {
    constexpr float kLargestTrim = 15.0F;
    return std::fabs(value) <= kLargestTrim ? IntegralOwner::HybridTrim : IntegralOwner::Pid;
}

std::optional<IntegralOwner> integral_owner(float value, const IntegralUse& use, const Deviations& deviations) {
    const IntegralOwner by_size = owner_by_size(value);
    IntegralOwner owner = by_size;
    if (deviations.selected_algorithm_takes_integral) {
        owner = owner_by_setting(use.selected);
    }
    const bool fits_pid = value >= kIdleFlowC && value <= static_cast<float>(use.cap_c);
    const bool fits = owner == IntegralOwner::Pid ? fits_pid : by_size == IntegralOwner::HybridTrim;
    return fits ? std::optional(owner) : std::nullopt;
}

IntegralText integral_text(float present, std::uint32_t unix_time_s) {
    return format_integral_message({.value = present, .unix_time_s = unix_time_s > kClockSetAfterS ? unix_time_s : 0});
}

IntegralStore::MessageResult IntegralStore::take_message(std::uint32_t now_ms, std::string_view text,
                                                         const IntegralUse& use) {
    if (message_done_ || start_is_over(now_ms)) {
        return MessageResult::NotNeeded;
    }
    const std::optional<float> value = parse_integral(text);
    if (!value.has_value() || !integral_owner(*value, use, deviations_).has_value()) {
        return MessageResult::Unreadable;
    }
    const std::uint32_t sent_s = parse_unix_time(text);
    // Without a time it is as if none had come. In the original it still cancels the copy in RTC memory.
    message_done_ = sent_s != 0 || !deviations_.stored_integral_stays_usable;
    if (sent_s == 0) {
        return MessageResult::WithoutTime;
    }
    waiting_ = IntegralMessage{.value = *value, .unix_time_s = sent_s};
    message_ms_ = now_ms;
    return MessageResult::Accepted;
}

std::optional<RestoredIntegral> IntegralStore::restore(const IntegralMoment& moment, float rtc_copy,
                                                       const IntegralUse& use) {
    if (is_paused(moment)) {
        return std::nullopt;
    }
    if (waiting_.has_value()) {
        const IntegralMessage message = *waiting_;
        if (const auto restored = use_message(message, moment, use)) {
            return restored;
        }
    }
    if (message_done_ || rtc_done_ || !start_is_over(moment.now_ms)) {
        return std::nullopt;
    }
    rtc_done_ = true;
    return assigned(rtc_copy, use);
}

void IntegralStore::end_restoring(IntegralOwner owner, const IntegralUse& use) {
    if (!deviations_.integral_kept_without_network || owner != owner_by_setting(use.selected)) {
        return;
    }
    waiting_.reset();
    message_done_ = true;  // also ends the waiting for the copy in RTC memory
}

/// Judges the waiting message as soon as the clock is set, and gives it up if that takes too long.
std::optional<RestoredIntegral> IntegralStore::use_message(const IntegralMessage& message, const IntegralMoment& moment,
                                                           const IntegralUse& use) {
    const bool clock_set = moment.unix_time_s > kClockSetAfterS;
    if (!clock_set && !has_elapsed(moment.now_ms, message_ms_, kClockWaitMs)) {
        return std::nullopt;
    }
    waiting_.reset();
    std::optional<RestoredIntegral> restored;
    // A time in the future gives a huge age and is refused too.
    if (clock_set && moment.unix_time_s - message.unix_time_s <= kLargestAgeS) {
        restored = assigned(message.value, use);
    }
    if (!restored.has_value() && deviations_.stored_integral_stays_usable) {
        message_done_ = false;  // as if it had not come, so the copy in RTC memory counts
    }
    return restored;
}

std::optional<RestoredIntegral> IntegralStore::assigned(float value, const IntegralUse& use) const {
    const std::optional<IntegralOwner> owner = integral_owner(value, use, deviations_);
    if (!owner.has_value()) {
        return std::nullopt;
    }
    return RestoredIntegral{.value = value, .owner = *owner};
}

IntegralStore::SaveOrder IntegralStore::save(const IntegralMoment& moment, float present) {
    if (is_paused(moment) || !saving(moment.now_ms)) {
        return {};
    }
    if (!std::isfinite(present)) {
        return save_not_finite(moment.network);
    }
    const SaveOrder order{.write_rtc = true, .publish = moment.network && publishing_is_due(moment.now_ms, present)};
    if (order.publish) {
        published_ = present;
        published_ms_ = moment.now_ms;
    }
    return order;
}

/// The original stores it. If it is the first one, no later value is published either, because every comparison with it
/// is false.
IntegralStore::SaveOrder IntegralStore::save_not_finite(bool network) {
    if (deviations_.only_finite_integral_saved) {
        return {};
    }
    if (network && !published_.has_value()) {
        published_ = std::numeric_limits<float>::quiet_NaN();
    }
    return {.write_rtc = true, .publish = false};
}

bool IntegralStore::publishing_is_due(std::uint32_t now_ms, float present) const {
    constexpr float kChange = 0.1F;
    constexpr std::uint32_t kRepeatMs = 3'600'000;
    if (!published_.has_value()) {
        return true;
    }
    // Without the repetition the time of a steady value gets too old to restore it (H14).
    if (deviations_.stored_integral_stays_usable && has_elapsed(now_ms, published_ms_, kRepeatMs)) {
        return true;
    }
    return std::fabs(present - *published_) > kChange;
}

/// The original does nothing without a network, not even with the copy in RTC memory.
bool IntegralStore::is_paused(const IntegralMoment& moment) const {
    return !moment.network && !deviations_.integral_kept_without_network;
}

bool IntegralStore::saving(std::uint32_t now_ms) {
    if (deviations_.stored_integral_stays_usable && waiting_.has_value()) {
        return false;
    }
    if (!saving_ && (message_done_ || start_is_over(now_ms))) {
        saving_ = true;
        saving_since_ms_ = now_ms;
    }
    // The original compares with a time that it never clears, so saving stops from day 24.9 to day 49.7 (H22).
    return saving_ && (deviations_.integral_saving_latched || deadline_passed(now_ms, saving_since_ms_));
}

bool IntegralStore::start_is_over(std::uint32_t now_ms) {
    if (!deviations_.integral_saving_latched) {
        return deadline_passed(now_ms, setup_ms_ + kStartMs);
    }
    start_over_ = start_over_ || has_elapsed(now_ms, setup_ms_, kStartMs);
    return start_over_;
}

}  // namespace ot3::control
