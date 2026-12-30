#pragma once

#include <algorithm>
#include <cstdint>

#include "ot3/burner_protection.h"

namespace ot3::test {

/// The rules, the watch and the hard limit of F05 a second time, for the random attack. Written from the text of
/// docs/features/F05-burner-protection.md alone, with its names and in its order, on a clock that never wraps. Only the
/// lines of the table "It steps aside" that look at one pass alone are taken from outside.
class SecondProgram {
public:
    /// One control pass. True: heat is held back.
    bool follow(std::int64_t now_ms, const control::ProtectionPass& pass, const control::ProtectionLevel& level,
                bool another_line_applies) {
        now_ = now_ms;
        const std::int64_t step_ms = has_passed_ ? now_ms - last_pass_ : 0;
        has_passed_ = true;
        last_pass_ = now_ms;
        heat_ = pass.flow_c > 10.0F;
        water_ = pass.boiler.dhw_active;
        e_ = pass.target_c - pass.room_c;
        day_ = day_ && now_ - day_from_ < 24 * 60 * kMinute;
        bool aside = another_line_applies || day_ || now_ < aside_until_;
        look_at_room(pass, level, aside);
        aside = aside || day_;
        if (aside) {
            state_ = {};
        } else {
            rules(pass, level);
        }
        last_target_ = pass.target_c;
        return hard_limit(level, step_ms, heat_ && !state_.asking);
    }
    [[nodiscard]] bool is_resting() const { return state_.resting; }
    [[nodiscard]] bool is_day_aside() const { return day_; }
    [[nodiscard]] std::int64_t flame_last() const { return state_.flame_last; }
    [[nodiscard]] std::int64_t rest_ms(const control::ProtectionLevel& level) const {
        return std::int64_t{level.rest_ms} * state_.f / kSpan;
    }
    [[nodiscard]] float starts_at_c(const control::ProtectionPass& pass, const control::ProtectionLevel& level) const {
        const float m = static_cast<float>(state_.m) / static_cast<float>(kSpan);
        return pass.lowest_c + std::min(level.margin_k * m, (pass.highest_c - pass.lowest_c) / 2);
    }

private:
    static constexpr std::int64_t kSecond = 1000;
    static constexpr std::int64_t kMinute = 60 * kSecond;
    static constexpr std::int64_t kSpan = 15 * kMinute;  // from 5 to 20 min

    /// The start values of the text.
    struct State {
        bool asking = true;
        bool resting = false;
        bool lit = false;
        bool burn_after_water = false;
        bool burning = false;
        bool cut_out = false;
        bool heat_before = false;
        bool by_boiler = false;
        bool no_margin = false;
        bool gap_seen = false;
        bool after_water = false;
        std::int64_t rest_from = 0;
        std::int64_t lit_from = 0;
        std::int64_t flame_last = 0;
        std::int64_t burn_from = 0;
        std::int64_t water_last = 0;
        std::int64_t f = 0;  // in kSpan
        std::int64_t m = 0;
    };

    void look_at_room(const control::ProtectionPass& pass, const control::ProtectionLevel& level, bool aside) {
        if (!watch_) {
            return;
        }
        if (aside || water_ || pass.target_c != watch_target_) {
            watch_ = false;
        } else if (e_ >= level.limit_k + 0.1F && e_ >= 0.25F) {
            watch_ = false;
            bad_ += 1;
            if (bad_ == 2) {
                bad_ = 0;
                day_ = true;
                day_from_ = now_;
            }
        } else if (now_ - watch_from_ >= 30 * kMinute) {
            watch_ = false;
            bad_ = 0;
        }
    }

    void rules(const control::ProtectionPass& pass, const control::ProtectionLevel& level) {
        const bool raised = pass.target_c - last_target_ > 0.05F && e_ > 0.05F;
        // 1
        if (water_) {
            state_.lit = state_.burning = false;
            state_.after_water = true;
            state_.water_last = now_;
        }
        if (now_ - state_.water_last >= 10 * kMinute) {
            state_.after_water = false;
        }
        // 2
        burn(pass, level);
        // 3
        if (state_.resting && (now_ - state_.rest_from >= rest_ms(level) || e_ >= level.limit_k)) {
            state_.resting = false;
            if (!raised) {
                watch_ = true;
                watch_from_ = now_;
                watch_target_ = pass.target_c;
            }
        }
        // 4
        if (raised) {
            state_.resting = state_.burning = false;
            state_.asking = true;
        }
        // 5 and 6
        const bool uses_pid =
            pass.algorithm != control::Algorithm::Curve && pass.algorithm != control::Algorithm::ConstantFlow;
        if (!heat_) {
            state_.asking = false;
        } else if (!state_.resting && !state_.asking) {
            state_.asking = !uses_pid || pass.wanted_c >= starts_at_c(pass, level) || e_ >= level.limit_k;
        }
    }

    void burn(const control::ProtectionPass& pass, const control::ProtectionLevel& level) {
        if (heat_ && !state_.heat_before) {
            state_.cut_out = false;
        }
        state_.heat_before = heat_;
        if (pass.boiler.flame && pass.boiler.ch_active && !water_ && state_.asking) {
            state_.flame_last = now_;
            state_.gap_seen = false;
            if (!state_.lit) {
                state_.lit = true;
                state_.lit_from = now_;
                state_.burn_after_water = state_.after_water;
            }
            if (!state_.burning) {
                state_.burning = true;
                state_.burn_from = now_;
            }
            return;
        }
        if (state_.lit && !state_.gap_seen) {
            state_.gap_seen = true;
            state_.by_boiler = state_.asking;
            state_.no_margin = state_.by_boiler || state_.cut_out;
        }
        if (!state_.lit || now_ - state_.flame_last < 30 * kSecond) {
            return;
        }
        const std::int64_t length = state_.flame_last - state_.lit_from;
        state_.lit = false;
        state_.cut_out = state_.cut_out || state_.by_boiler;
        const bool says_nothing = length < 15 * kSecond || (state_.burn_after_water && length < 10 * kMinute);
        if (!says_nothing) {
            state_.f = length <= 5 * kMinute ? kSpan : std::max<std::int64_t>(20 * kMinute - length, 0);
            state_.m = state_.no_margin ? 0 : state_.f;
        }
        const bool no_rest = !state_.burning || state_.flame_last - state_.burn_from < 15 * kSecond || says_nothing ||
                             e_ >= level.limit_k - 0.05F || rest_ms(level) < 10 * kMinute;
        state_.burning = false;
        if (!no_rest) {
            state_.resting = true;
            state_.rest_from = state_.flame_last;
            state_.asking = false;
            bad_ = watch_ ? 0 : bad_;  // the next rest begins: that watch was good
            watch_ = false;
        }
    }

    bool hard_limit(const control::ProtectionLevel& level, std::int64_t step_ms, bool wants_hold) {
        if (!heat_) {
            gap_ += step_ms;
            held_ = gap_ >= 30 * kMinute ? 0 : held_;
            return false;
        }
        const std::int64_t gap = held_ > 0 && gap_ < 2 * kMinute ? gap_ : 0;
        gap_ = 0;
        if (!wants_hold) {
            held_ = cold_ = 0;
            return false;
        }
        held_ += gap + step_ms;
        cold_ += e_ >= level.limit_k ? step_ms : 0;
        if (held_ <= 60 * kMinute && cold_ <= 3 * kMinute) {
            return true;
        }
        aside_until_ = now_ + (cold_ > 3 * kMinute ? 60 : 10) * kMinute;
        held_ = cold_ = 0;
        state_ = {};
        return false;
    }

    State state_;
    bool has_passed_ = false;
    bool heat_ = false;
    bool water_ = false;
    float e_ = 0.0F;
    float last_target_ = 100.0F;  // so that the first pass is no raise
    std::int64_t now_ = 0;
    std::int64_t last_pass_ = 0;
    bool watch_ = false;
    float watch_target_ = 0.0F;
    std::int64_t watch_from_ = 0;
    int bad_ = 0;
    bool day_ = false;
    std::int64_t day_from_ = 0;
    std::int64_t held_ = 0;
    std::int64_t gap_ = 0;
    std::int64_t cold_ = 0;
    std::int64_t aside_until_ = 0;
};

}  // namespace ot3::test
