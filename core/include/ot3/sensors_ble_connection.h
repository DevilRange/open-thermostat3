#pragma once

#include <cstdint>
#include <optional>
#include <span>

#include "ot3/sensors_ble_packet.h"

namespace ot3::sensors {

/// Charge from the voltage: 0 up to 2200 mV, 100 from 3100 mV (spec 05b, 7.5).
[[nodiscard]] std::uint8_t battery_percent(std::uint16_t battery_mv);

/// The value that a thermometer with the maker's firmware gives over a connection. Longer values than expected are
/// accepted, shorter ones refused.
[[nodiscard]] std::optional<ThermometerValues> decode_connected_value(std::span<const std::uint8_t> value);

/// Where a read is, or that none is under way.
enum class ReadStep : std::uint8_t { None, Connect, FindService, FindCharacteristic, ReadValue };

/// Connected mode (spec 05b, 7.5): when a read is due, and how long each of its steps may take.
class ReadSchedule {
public:
    /// The driver closes the connection so long after the value or a failure. The pause starts then.
    static constexpr std::uint32_t kCloseDelayMs = 500;

    /// `unplanned_read_is_due`: B119, see sensor_deviations.h.
    explicit ReadSchedule(bool unplanned_read_is_due) : unplanned_read_is_due_(unplanned_read_is_due) {}

    void switch_on() { is_on_ = true; }
    /// A read under way is cut.
    void switch_off();
    [[nodiscard]] bool is_on() const { return is_on_; }

    /// To be called in every pass, also while the source is not in use.
    void update(std::uint32_t now_ms);

    /// It is time to start a read.
    [[nodiscard]] bool is_due(std::uint32_t now_ms) const;
    void start(std::uint32_t now_ms);
    /// 8 bits, of the last read started. The first one has 1.
    [[nodiscard]] std::uint8_t number() const { return number_; }
    [[nodiscard]] ReadStep step() const { return step_; }
    /// The current step is done, the next one begins. After a success the handles are known, so that the next read has
    /// two steps only. The last step ends with succeed() or fail().
    void next_step(std::uint32_t now_ms);
    /// The current step takes too long: the read has failed.
    [[nodiscard]] bool has_timed_out(std::uint32_t now_ms) const;

    void succeed(std::uint32_t now_ms, std::uint32_t close_delay_ms = kCloseDelayMs);
    /// Without a connection, or if it was cut, the pause starts at once.
    void fail(std::uint32_t now_ms, std::uint32_t pause_ms);
    /// The driver has to close the connection now. The read has failed then, unless its value still came.
    [[nodiscard]] bool is_cut() const { return is_cut_; }
    void forget_handles() { knows_handles_ = false; }

    [[nodiscard]] std::uint32_t next_read_ms() const { return next_read_ms_; }
    /// The Bluetooth stack is off: from a success to the next read.
    [[nodiscard]] bool is_resting(std::uint32_t now_ms) const { return is_resting_ && !is_due(now_ms); }

private:
    void plan(std::uint32_t due_ms);
    [[nodiscard]] bool is_time(std::uint32_t now_ms) const;

    std::uint32_t step_started_ms_ = 0;
    std::uint32_t next_read_ms_ = 0;
    std::uint8_t number_ = 0;
    ReadStep step_ = ReadStep::None;
    bool unplanned_read_is_due_;
    bool is_on_ = false;
    bool is_planned_ = false;
    bool is_cut_ = false;
    bool knows_handles_ = false;  // from a success to the next failure or another thermometer
    bool is_resting_ = false;
};

/// Watches over the driver: a read must end, whatever happens (spec 05b, 7.5).
class ReadGuard {
public:
    enum class Action : std::uint8_t {
        None,
        RestartStack,  ///< the Bluetooth stack, at once; connected mode ends. Told once
        RestartUnit,   ///< the whole thermostat, 1 s later
    };

    void read_started(std::uint32_t now_ms);
    void read_ended() { state_ = State::Idle; }
    [[nodiscard]] Action check(std::uint32_t now_ms, bool is_connected_mode);

private:
    enum class State : std::uint8_t { Idle, Reading, StackRestarted };

    std::uint32_t since_ms_ = 0;
    State state_ = State::Idle;
};

}  // namespace ot3::sensors
