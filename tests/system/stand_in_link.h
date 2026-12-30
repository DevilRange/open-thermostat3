#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "ot_word.h"
#include "thermostat_port.h"
#include "uart_frame.h"

namespace ot3::sim {

/// The link side of the stand-in: asks the boiler one data ID after the other and remembers what the control needs.
class StandInLink {
public:
    struct Faults {
        bool compares_directly = false;  ///< time stamps, instead of their difference
        bool heating_bit_stuck = false;
        bool ignores_loss = false;
        bool silent_after_restart = false;
        bool ignores_hot_water_range = false;
    };

    explicit StandInLink(const Faults& faults) : faults_(faults) {}

    void start(std::uint32_t now_ms, StartReason reason);
    void take(std::uint32_t now_ms, std::span<const std::uint8_t> bytes);

    struct Orders {
        float flow_c = static_cast<float>(kIdleFlowC);
        bool heating = false;
        bool hot_water = false;
        float room_target_c = 0.0F;
        std::optional<float> room_c;
        float hot_water_c = 0.0F;
        float user_limit_c = 0.0F;  ///< 0 = none
    };
    /// Appends the next word if it is time for one.
    void send(std::uint32_t now_ms, const Orders& orders, std::vector<std::uint8_t>& to_stm32);

    [[nodiscard]] bool lost() const { return memory_.lost; }
    [[nodiscard]] float boiler_limit_c() const;
    [[nodiscard]] std::optional<float> outside_c() const { return memory_.outside_c; }
    [[nodiscard]] std::optional<float> take_external();

private:
    struct Memory {
        FrameReader reader;
        bool silent = false;
        bool waiting = false;
        std::uint32_t deadline_ms = 0;
        std::uint32_t last_answer_ms = 0;
        bool lost = false;
        std::size_t next = 0;
        std::size_t next_slow = 0;
        std::optional<bool> first_heating;
        float max_setpoint_c = 80.0F;
        float upper_bound_c = 80.0F;
        bool upper_bound_known = false;
        float hot_water_lowest_c = 0.0F;
        float hot_water_highest_c = 100.0F;
        std::optional<float> outside_c;
        int outside_unknown = 0;
        std::optional<float> external_c;
    };

    void take_answer(std::uint32_t now_ms, std::span<const std::uint8_t> payload);
    void take_values(const Word& answer);
    void take_outside(const Word& answer);
    void take_hot_water_range(const Word& answer);
    [[nodiscard]] bool deadline_passed(std::uint32_t now_ms) const;
    [[nodiscard]] std::uint8_t next_id();
    [[nodiscard]] Word build(std::uint8_t id, const Orders& orders);
    [[nodiscard]] Word limit_word(float user_limit_c);

    Faults faults_;
    Memory memory_;
    bool outside_seen_ = false;    // in flash: this boiler has sent another value than 0.0
    bool limit_written_ = false;   // the boiler holds a limit of the user
    bool limit_is_read_ = false;   // read and write in turns, because only a report tells the real limit
    bool restores_limit_ = false;  // and gets its own back, until it has confirmed that
};

}  // namespace ot3::sim
