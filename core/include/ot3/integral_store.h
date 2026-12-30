#pragma once

#include <cstdint>
#include <optional>
#include <string_view>

#include "ot3/control_settings.h"
#include "ot3/deviations.h"
#include "ot3/integral_text.h"

namespace ot3::control {

/// Which controller an integral belongs to.
enum class IntegralOwner : std::uint8_t { Pid, HybridTrim };

struct RestoredIntegral {
    float value;
    IntegralOwner owner;
};

/// What decides whether a stored value can be used.
struct IntegralUse {
    Algorithm selected = Algorithm::Pid;  ///< the setting
    std::uint8_t cap_c = 0;               ///< present highest flow setpoint
};

/// Why the device has started, as far as it matters for the copy in RTC memory.
enum class RestartCause : std::uint8_t {
    Software,      ///< a wanted restart, ESP_RST_SW
    TaskWatchdog,  ///< ESP_RST_TASK_WDT
    Other,         ///< everything else: power on, brown-out, crash, interrupt watchdog, unknown
};

/// What the RTC memory may hold after a start: the copy after a restart by software or by the task watchdog, otherwise
/// 0 (spec 01, 4.12; spec 05e, 14). To be called once at the start, before anything else reads the memory, and the
/// result has to be written back to it: else rubbish from a power-on counts after the next restart by software.
[[nodiscard]] float integral_after_start(RestartCause cause, float rtc_memory);

/// Time and network in one pass.
struct IntegralMoment {
    std::uint32_t now_ms;
    std::uint32_t unix_time_s;  ///< can be anything while the clock is not set
    bool network;               ///< Wi-Fi is connected
};

/// The value to store: Hybrid's trim if Hybrid ran in the last control pass, otherwise the PID integral.
[[nodiscard]] float integral_to_store(Algorithm algorithm_in_use, float pid_integral, float hybrid_trim);

/// How the original decides whose a value is: from -15 to 15 it is Hybrid's trim, everything else, also NaN, the PID's.
/// So a PID integral from 10 to 15 goes to Hybrid (H14).
[[nodiscard]] IntegralOwner owner_by_size(float value);

/// Whose a stored value is; nothing if it does not fit there.
[[nodiscard]] std::optional<IntegralOwner> integral_owner(float value, const IntegralUse& use,
                                                          const Deviations& deviations);

/// Keeps the integral over a restart in two copies, RTC memory and a retained MQTT message (spec 01, 4.12). It only
/// decides. Reading, writing and sending is the caller's work. One pass is `restore`, then `save`, every 250 ms from
/// the start, with or without a network.
class IntegralStore {
public:
    enum class MessageResult : std::uint8_t { NotNeeded, Unreadable, WithoutTime, Accepted };

    struct SaveOrder {
        bool write_rtc = false;
        bool publish = false;
    };

    IntegralStore(const Deviations& deviations, std::uint32_t setup_ms)
        : deviations_(deviations), setup_ms_(setup_ms) {}

    /// The retained message has arrived.
    [[nodiscard]] MessageResult take_message(std::uint32_t now_ms, std::string_view text, const IntegralUse& use);

    /// First half of a pass. A result goes to the PID or to Hybrid's trim, as its owner says; both limit it.
    /// `rtc_copy` is the RTC memory, which has gone through `integral_after_start`.
    [[nodiscard]] std::optional<RestoredIntegral> restore(const IntegralMoment& moment, float rtc_copy,
                                                          const IntegralUse& use);
    /// The user has set the integral of `owner`. If it is the one that a copy would replace, none is restored any more,
    /// and saving starts now (B155).
    void end_restoring(IntegralOwner owner, const IntegralUse& use);
    /// Second half of a pass, with the value in force after the restoring.
    [[nodiscard]] SaveOrder save(const IntegralMoment& moment, float present);

private:
    [[nodiscard]] bool is_paused(const IntegralMoment& moment) const;
    [[nodiscard]] bool start_is_over(std::uint32_t now_ms);
    [[nodiscard]] std::optional<RestoredIntegral> assigned(float value, const IntegralUse& use) const;
    [[nodiscard]] std::optional<RestoredIntegral> use_message(const IntegralMessage& message,
                                                              const IntegralMoment& moment, const IntegralUse& use);
    [[nodiscard]] bool saving(std::uint32_t now_ms);
    [[nodiscard]] SaveOrder save_not_finite(bool network);
    [[nodiscard]] bool publishing_is_due(std::uint32_t now_ms, float present) const;

    Deviations deviations_;
    std::uint32_t setup_ms_;
    std::uint32_t message_ms_ = 0;       // when `waiting_` arrived
    std::uint32_t saving_since_ms_ = 0;  // valid if `saving_`
    std::uint32_t published_ms_ = 0;     // valid if `published_`
    std::optional<IntegralMessage> waiting_;
    std::optional<float> published_;
    bool message_done_ = false;  // a message was evaluated; no other source counts any more
    bool rtc_done_ = false;
    bool start_over_ = false;
    bool saving_ = false;
};

/// Text to publish. The time is left out while the clock is not set.
[[nodiscard]] IntegralText integral_text(float present, std::uint32_t unix_time_s);

}  // namespace ot3::control
