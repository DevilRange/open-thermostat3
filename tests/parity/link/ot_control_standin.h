#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "ot3/ot_link.h"
#include "ot3/request_rules.h"

namespace ot3::test {

/// Takes the place of the control step (spec 01) in the tests of the link. It knows only what the vectors of spec 02
/// need: fixed flow setpoint, heating off, boiler lost, calibration, cooling (spec 02, 4.10). No heating algorithm.
struct ControlStandIn {
    control::RequestInputs inputs{.mode = {.ch_enable = true}, .hot_water_enabled = true};
    float room_filtered_c = 0.0F;
    std::uint8_t cooling_level_percent = 0;
    float manual_setpoint_c = 10.0F;
    bool calibrating = false;
    bool room_known = false;
    std::uint8_t pid_max_c = 80;
    float pid_integral = 30.0F;
    std::uint32_t cooling_changed_ms = 0;

    /// What the link gets at this moment, with the wishes by the rule of the control itself.
    [[nodiscard]] link::ControlRequest request() const {
        return {.flow_setpoint_c = inputs.flow_c,
                .room_known = room_known,
                .room_filtered_c = room_filtered_c,
                .wishes = control::decide_requests(inputs),
                .cooling_mode = inputs.mode.cooling,
                .cooling_level_percent = cooling_level_percent};
    }

    void run(link::ControlWork work, std::uint32_t now_ms, const link::OpenThermLink& link, float room_c) {
        if (work == link::ControlWork::Full) {
            filter_room(room_c);
            inputs.flow_c = std::min(std::max(wanted_flow(now_ms, link), 10.0F), static_cast<float>(pid_max_c));
        }
        if (work != link::ControlWork::None) {
            cool(now_ms, link);
        }
    }

    /// Upper limit of the PID after an answer to ID 49 or 57 (spec 02, 4.9 "PID limits").
    void set_limits(const link::OpenThermLink& link) {
        const std::uint8_t boiler_max_c = std::min(link.boiler.max_ch_setpoint_c, link.boiler.ch_upper_c);
        const std::uint8_t user_max_c = link.settings.max_ch_setpoint_c;
        pid_max_c = user_max_c >= 11 && user_max_c < boiler_max_c ? user_max_c : boiler_max_c;
        pid_integral = std::clamp(pid_integral, 10.0F, static_cast<float>(pid_max_c));
    }

private:
    void filter_room(float room_c) {
        constexpr float kFilterFactor = 0.00833F;
        room_filtered_c = room_known ? std::fma(kFilterFactor, room_c - room_filtered_c, room_filtered_c) : room_c;
        room_known = true;
    }

    [[nodiscard]] float wanted_flow(std::uint32_t now_ms, const link::OpenThermLink& link) const {
        const bool is_lost = link.presence.is_lost(now_ms);
        if (calibrating && !is_lost) {
            return 65.0F;
        }
        return is_lost || !inputs.mode.ch_enable || !inputs.mode.manual ? 10.0F : manual_setpoint_c;
    }

    void cool(std::uint32_t now_ms, const link::OpenThermLink& link) {
        const bool possible = inputs.mode.cooling && link.boiler.cooling_supported && room_known &&
                              !inputs.hybrid_call && !link.presence.is_lost(now_ms);
        const float difference_k = room_filtered_c - link.room_target.target_c();
        const std::uint32_t since_change_ms = now_ms - cooling_changed_ms;
        const bool call_before = inputs.cooling_called;
        if (!possible) {
            inputs.cooling_called = false;
        } else if (!call_before) {
            inputs.cooling_called = difference_k >= 0.3F && (cooling_changed_ms == 0 || since_change_ms > 299'999);
        } else if (difference_k <= -0.2F && since_change_ms > 179'999) {
            inputs.cooling_called = false;
        }
        if (inputs.cooling_called != call_before) {
            cooling_changed_ms = now_ms;
        }
        const float level = std::clamp(std::round(difference_k * 0.5F * 100.0F), 20.0F, 100.0F);
        cooling_level_percent = inputs.cooling_called ? static_cast<std::uint8_t>(level) : std::uint8_t{0};
    }
};

}  // namespace ot3::test
