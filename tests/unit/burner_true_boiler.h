#pragma once

#include <algorithm>
#include <cstdint>
#include <random>

#include "ot3/ot_answers.h"
#include "ot3/ot_frame.h"
#include "ot3/ot_link.h"

namespace ot3::test {

/// Numbers for the random attack on burner protection.
class Dice {
public:
    explicit Dice(std::uint32_t seed) : random_(seed) {}
    [[nodiscard]] std::uint32_t below(std::uint32_t count) { return static_cast<std::uint32_t>(random_() % count); }
    [[nodiscard]] bool one_in(std::uint32_t count) { return below(count) == 0; }
    [[nodiscard]] float between(float lowest, float highest) {
        return lowest + ((highest - lowest) * static_cast<float>(below(1001)) / 1000.0F);
    }

private:
    std::mt19937 random_;
};

/// A boiler of which the test knows what it really does. After a burn it lights again after 65 s at the earliest. Taps
/// of 1 to 10 s and long ones, a flame that outlives them by up to 20 s, gaps of the flame of up to 12 s. All times are
/// invented.
class TrueBoiler {
public:
    TrueBoiler(Dice& dice, bool drops_ch_active) : dice_(dice), drops_ch_active_(drops_ch_active) {}

    void advance(std::int64_t step_ms, bool is_asked) {
        is_asked_ = is_asked;
        gap_ms_ -= step_ms;
        after_flame_ms_ -= step_ms;
        wait_ms_ -= step_ms;
        turn_tap(step_ms);
        if (heats_) {
            burn_left_ms_ -= step_ms;
            gap_ms_ = dice_.one_in(400) ? 1000 + dice_.below(11'000) : gap_ms_;
            if (burn_left_ms_ <= 0 || (!is_asked && dice_.one_in(3))) {
                heats_ = false;
                wait_ms_ = 65'000 + dice_.below(400'000);
            }
        } else if (is_asked && tap_ms_ <= 0 && wait_ms_ <= 0 && dice_.one_in(5)) {
            heats_ = true;
            gap_ms_ = 0;
            burn_left_ms_ = burn_length_ms();
        }
    }
    /// The flame burns for the heating.
    [[nodiscard]] bool heating_flame() const { return heats_ && gap_ms_ <= 0; }
    [[nodiscard]] link::BurnBits truth() const {
        const bool other_flame = tap_ms_ > 0 || after_flame_ms_ > 0;
        return {.flame = heating_flame() || other_flame,
                .ch_active = is_asked_ && (!drops_ch_active_ || heating_flame() || other_flame),
                .dhw_active = tap_ms_ > 0};
    }

private:
    void turn_tap(std::int64_t step_ms) {
        if (tap_ms_ <= 0) {
            if (dice_.one_in(1500)) {
                tap_ms_ = dice_.one_in(2) ? 1000 + dice_.below(9000) : 20'000 + dice_.below(400'000);
                heats_ = false;
                wait_ms_ = 0;
            }
            return;
        }
        tap_ms_ -= step_ms;
        if (tap_ms_ <= 0) {
            after_flame_ms_ = dice_.one_in(2) ? dice_.below(20'000) : 0;
            wait_ms_ = dice_.one_in(2) ? 0 : 65'000 + dice_.below(200'000);
        }
    }
    std::int64_t burn_length_ms() {
        switch (dice_.below(4)) {
            case 0:
                return 1000 + dice_.below(20'000);
            case 1:
                return 20'000 + dice_.below(100'000);
            case 2:
                return 120'000 + dice_.below(600'000);
            default:
                return 600'000 + dice_.below(3'000'000);
        }
    }

    Dice& dice_;
    bool drops_ch_active_;
    bool is_asked_ = false;
    bool heats_ = false;
    std::int64_t burn_left_ms_ = 0;
    std::int64_t gap_ms_ = 0;
    std::int64_t tap_ms_ = 0;
    std::int64_t after_flame_ms_ = 0;
    std::int64_t wait_ms_ = 0;
};

/// What of it reaches the thermostat: an answer to ID 0 every 1 to 3 s, through the real link.
class HeardBits {
public:
    explicit HeardBits(Dice& dice, std::uint32_t now_ms) : dice_(dice), link_(link::make_link(now_ms, {})) {}

    link::BurnBits hear(std::uint32_t now_ms, const link::BurnBits& truth) {
        silent_passes_ = silent_passes_ > 0 ? silent_passes_ - 1 : static_cast<int>(dice_.below(3));
        if (silent_passes_ == 0) {
            const unsigned status =
                (truth.ch_active ? 2U : 0U) | (truth.dhw_active ? 4U : 0U) | (truth.flame ? 8U : 0U);
            std::uint32_t word = static_cast<std::uint32_t>(link::MessageType::ReadAck) << 28U | status;
            word |= link::has_good_parity(word) ? 0U : 0x8000'0000U;
            (void)link::handle_answer(link_, now_ms, {.word = word, .status = link::answer_status::kSuccess});
        }
        return link::burn_bits(link_.boiler);
    }

private:
    Dice& dice_;
    link::OpenThermLink link_;
    int silent_passes_ = 0;
};

}  // namespace ot3::test
