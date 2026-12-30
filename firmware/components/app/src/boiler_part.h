#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

#include "boiler_task.h"
#include "hybrid_part.h"
#include "kept_integral.h"
#include "ot3/boiler_side.h"
#include "ot3/burner_report.h"
#include "ot3/deviations.h"
#include "ot3/hybrid_settings.h"
#include "ot3/integral_store.h"
#include "ot3/legionella_run.h"
#include "ot3/network/readings.h"
#include "ot3/orders.h"
#include "ot3/ot_traffic.h"
#include "reserved_memory.h"
#include "shared.h"
#include "traffic_log.h"

namespace ot3::reserved {
struct BurnerMemory;
}

namespace ot3::app {

/// What the main loop gives to the OpenTherm task, in every pass.
struct BoilerInput {
    control::Orders orders;         ///< without a settings pass before it nothing is sent
    control::LocalTime time{};      ///< until the first pass of the main loop the clock is not set
    std::uint32_t unix_time_s = 0;  ///< anything while the clock is not set
    bool network = false;           ///< Wi-Fi is connected
    hybrid::Settings hybrid;
    bool pulses_at_lowest_power = false;  ///< setting `pwmId14Zero`
    bool logs_words = false;              ///< setting `otPrint`: every word appears on the serial console
};

/// What the user has asked for since the start. Only counted, so that nothing gets lost between the two tasks.
struct Demands {
    std::uint32_t curve_edits = 0;       ///< the flow at the design temperature was changed: forget the learned one
    std::uint32_t learned_resets = 0;    ///< "Reset learned values"
    std::uint32_t learned_changes = 0;   ///< learned values were changed in the settings, see take_over_learned()
    std::uint32_t hot_water_boosts = 0;  ///< 60 degrees for 60 minutes
    std::uint32_t calibration_orders = 0;
    bool calibration_wanted = false;  ///< the last of these orders: start, not cancel
};

/// What Hybrid has learned, once per hour, to be stored.
struct LearnedByHybrid {
    std::uint32_t number = 0;  ///< of the hour, 0 = nothing yet
    Demands after;             ///< what was done before; if there were others since, this is out of date
    hybrid::LearnedValues values;
};

/// Orders from the settings alone, for the time until the main loop has read the sensors: starting them can take longer
/// than the 500 ms after which the original sends its first word.
[[nodiscard]] control::Orders first_orders(const control::ControlSettings& settings);

/// What the OpenTherm task knew at the end of its last pass, for everybody else.
struct BoilerState {
    link::BoilerModel model;
    std::optional<link::BoilerPresence> presence;  ///< nothing before start()
    control::BoilerOutside outside;
    Requests requests;                 ///< the bits that ID 0 carries
    float flow_target_c = kIdleFlowC;  ///< ID 1
    std::optional<float> flow_cap_c;   ///< CH max in effect; nothing before the first orders
    float integral_c = 0.0F;           ///< of the PID
    bool integral_restored = false;    ///< a stored one is no longer awaited
    float room_filtered_c = 0.0F;      ///< as the control works with it; 0 while it is not known
    float room_target_c = 0.0F;        ///< likewise: the user's or the one from the boiler's side
    link::RemoteOverride remote;       ///< room target from the boiler's side
    link::ExchangeStatistics statistics;
    link::CapabilityRecord capabilities;  ///< to be stored whenever it changes
    LearnedByHybrid learned;
    hybrid::Result hybrid;
    network::HybridFigures hybrid_figures{};
    bool heat_pump_likely = false;
    bool pulses_at_lowest_power = false;    ///< spec 04b, 4.5
    bool calibrating = false;               ///< of the lowest boiler power
    bool modulation_limit_ignored = false;  ///< by the boiler
    link::CapabilityMap abilities{
        firmware_deviations().no_quarantine_for_steady_values};  ///< which data IDs the boiler knows
    bool hot_water_boost = false;
    std::uint32_t passes = 0;         ///< grows with every pass of the task, may wrap; a new version proves itself so
    bool stm32_has_answered = false;  ///< since the start, also if only to say that the boiler is silent
};

/// No valid answer for a minute. The start counts as an answer, as in the original (spec 02, 4.12).
[[nodiscard]] inline bool is_boiler_lost(const BoilerState& state, std::uint32_t now_ms) {
    return state.presence && state.presence->is_lost(now_ms);
}

/// For the state on the page and the symbol on the screen: whether the last answer was in time.
[[nodiscard]] inline link::Connection shown_connection(const BoilerState& state, std::uint32_t now_ms) {
    return state.presence ? state.presence->connection(now_ms, state.model.fault) : link::Connection::None;
}

/// Link and control of the boiler, which belong to the OpenTherm task alone (B131). Orders and state are copies.
class BoilerPart final : public BoilerWork {
public:
    /// Before the task starts, with what was learned before the restart: about the boiler and by Hybrid.
    void start(std::uint32_t now_ms, const link::CapabilityRecord& stored, const hybrid::LearnedValues& learned = {});

    // For the main loop
    void tell(const BoilerInput& input);
    [[nodiscard]] BoilerState state() const { return state_.get(); }
    /// The user has changed the flow at the design temperature.
    void forget_learned_flow() { ++demands_.curve_edits; }
    void forget_everything_learned() { ++demands_.learned_resets; }
    /// Something else than take_learned() has changed learned values in the settings (B185).
    void take_over_learned(const hybrid::LearnedChanges& changes);
    /// Calibration of the lowest boiler power. False if it cannot start: one is running, or the boiler is lost or
    /// known to ignore the modulation limit.
    [[nodiscard]] bool start_calibration(std::uint32_t now_ms);
    void cancel_calibration();
    /// Hot water of 60 degrees for 60 minutes, against legionella. False if the boiler is lost or lets nobody set that
    /// temperature: the 60 minutes would pass without an effect.
    [[nodiscard]] bool boost_hot_water(std::uint32_t now_ms);
    /// Nothing if there is nothing new, or if the user has made it out of date.
    [[nodiscard]] std::optional<hybrid::LearnedValues> take_learned();
    /// Goes with the next orders, so that limits changed at the same time hold for it already.
    void set_integral(const control::RestoredIntegral& integral) { integral_to_tell_ = integral; }
    /// From now on the integral is restored and saved, with or without a network (B155).
    void start_keeping_integral(control::RestartCause cause) { kept_integral_.start(cause); }
    /// The retained MQTT message with the integral has arrived.
    void hand_over_integral_message(std::string_view text);
    /// The retained message that is to be sent, once. The newest one, as of the time when it became due.
    [[nodiscard]] std::optional<control::IntegralText> take_integral_to_publish() {
        return integral_to_publish_.take();
    }
    [[nodiscard]] TrafficLog& traffic_log() { return traffic_log_; }
    /// When burner protection (F05) acts, how long and why, as of the last control pass. `is_on` is false while the
    /// user has it switched off: then nothing of it is told anywhere.
    void read_burner_report(control::BurnerReport& target) const;

    // For the task
    void take_answer(std::uint32_t now_ms, const link::OpenThermAnswer& answer) override;
    [[nodiscard]] Pass pass(std::uint32_t now_ms) override;

private:
    void meet_demands(std::uint32_t now_ms, BoilerSide& side, const Demands& asked);
    void keep_what_was_learned(std::uint32_t now_ms);
    void keep_integral(std::uint32_t now_ms);
    void publish(std::uint32_t now_ms);
    void log_word(const link::TrafficEntry& entry);

    std::optional<BoilerSide> side_;  // exists since start()
    HybridPart hybrid_;
    link::CapabilityRecord capabilities_;
    std::uint32_t learned_ms_ = 0;
    Demands done_;                    // belongs to the task
    Demands demands_;                 // belongs to the main loop, as the next one
    std::uint32_t taken_number_ = 0;  // LearnedByHybrid::number
    Shared<Demands> asked_;
    Shared<hybrid::LearnedChanges> new_learned_;  // set before the demands that count it
    std::uint32_t orders_seen_ = 0;               // Orders::revision
    std::uint32_t passes_ = 0;
    bool stm32_has_answered_ = false;
    BoilerInput input_now_;  // both belong to the task, whose stack is small
    BoilerState state_now_;
    Shared<BoilerInput> input_;
    Shared<BoilerState> state_;
    std::optional<control::RestoredIntegral> integral_to_tell_;  // belongs to the main loop
    Shared<std::optional<control::RestoredIntegral>> new_integral_;

    /// Longer ones are no such message.
    struct MessageText {
        static constexpr std::size_t kLongest = 40;
        std::array<char, kLongest> characters{};
        std::size_t size = 0;
    };
    KeptIntegral kept_integral_;
    std::uint32_t integral_ms_ = 0;
    Shared<std::optional<MessageText>> integral_message_;
    Shared<std::optional<control::IntegralText>> integral_to_publish_;
    TrafficLog traffic_log_{reserved::traffic_log()};
    reserved::BurnerMemory* burner_ = nullptr;  // exists since start()
    mutable board::Lock burner_lock_;           // of BurnerMemory::report
};

}  // namespace ot3::app
