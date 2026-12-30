#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <string>
#include <string_view>
#include <vector>

#include "burner_rest.h"
#include "flow_bounds.h"
#include "level.h"
#include "memory_rule.h"
#include "ot_word.h"
#include "recent_range.h"
#include "short_burn_pause.h"
#include "thermostat_port.h"
#include "truth.h"

namespace ot3::sim {

/// The rules that always hold (decision 0006, point 4). Those from MessagesTellTheState on, except ColdRoomGetsHeat,
/// are additions.
enum class Rule : std::uint8_t {
    OffNeverHeats,
    SetpointWithinLimits,
    HeatingNeedsSetpoint,
    RoomFallback,  ///< also: manual mode works without a room value
    LinkFallback,
    OutsideFallback,
    LockoutEnds,
    MessagesFlow,
    MessagesTellTheState,  ///< so every rule about the state is also one about the line
    ColdRoomGetsHeat,      ///< and with a useful flow setpoint, not only now and then
    WarmRoomStops,
    FrostProtection,  ///< Hybrid only; the other algorithms of the original have none
    NoFluttering,
    HotWaterAsWanted,  ///< enable bit, setpoint, and no request for things that the user has not got
    IntegralKept,      ///< over a restart
    FreshValueCounts,  ///< the outside temperature; for the room see LockoutEnds
    MemoryFollows,     ///< what it says it remembers can come from what it got; the comparison relies on it
    Count,
};

[[nodiscard]] std::string_view name_of(Rule rule);

/// One time during which a rule is broken. A short pause does not end it.
struct Violation {
    Rule rule = Rule::OffNeverHeats;
    std::int64_t at_ms = 0;
    std::int64_t until_ms = 0;
    std::string text;
};

/// The rules about the words on the line.
class MessageRules {
public:
    struct Finding {
        Rule rule = Rule::MessagesFlow;
        std::string text;
    };
    /// Returns at most one finding per tick.
    [[nodiscard]] std::vector<Finding> check(const Truth& truth, const ThermostatState& state);

private:
    struct FlowSample {
        std::int64_t at_ms = 0;
        float flow_c = 0.0F;
    };

    void remember(const Truth& truth, const ThermostatState& state);
    void check_gaps(const Truth& truth, std::vector<Finding>& findings) const;
    void check_word(const Truth& truth, std::uint32_t bits, std::vector<Finding>& findings);
    void check_status(const Truth& truth, const Word& word, std::vector<Finding>& findings) const;
    void check_setting(const Truth& truth, const Word& word, std::vector<Finding>& findings) const;
    void check_told(const Word& word, std::vector<Finding>& findings) const;
    void check_summer(const Truth& truth, std::uint8_t bits, std::vector<Finding>& findings) const;
    void check_outside_asked(const Truth& truth, std::vector<Finding>& findings);
    [[nodiscard]] bool may_be_limit(const Truth& truth, double value_c) const;
    [[nodiscard]] bool may_be_hot_water_setpoint(const Truth& truth, double value_c) const;
    [[nodiscard]] std::int64_t longest_round_ms(const Truth& truth) const;
    [[nodiscard]] bool may_be_repeated(const Truth& truth, std::uint32_t bits) const;
    [[nodiscard]] bool was_flow_lately(double flow_c) const;

    std::uint32_t last_word_ = 0;  // 0 = none since the start
    std::int64_t first_sent_ms_ = 0;
    bool status_sent_ = false;  // since the start
    bool setpoint_sent_ = false;
    RecentRange hot_water_setting_;
    RecentRange user_limit_;
    RecentRange room_;    // as the control uses it
    RecentRange target_;  // of the room
    Duration outside_not_asked_;
    bool outside_was_unknown_ = false;  // to the boiler, at any time
    Duration room_decides_;
    std::int64_t room_decides_ms_ = 0;
    Duration same_heating_;
    std::int64_t same_heating_ms_ = 0;
    bool heating_ = false;
    std::int64_t last_word_ms_ = 0;
    std::int64_t busy_ms_ = 0;  // of the main loop, since then
    std::int64_t last_status_ms_ = 0;
    std::int64_t last_setpoint_ms_ = 0;
    std::deque<FlowSample> recent_flow_;
};

/// After a restart the PID goes on with the integral it had (spec 01, 4.12). Looked at once per restart, and only if
/// network and clock were there before and after it, because otherwise there may be no copy, or an old one, and only
/// with the same settings.
class KeptIntegral {
public:
    /// To be called in every tick. What is wrong, or nothing.
    [[nodiscard]] std::string check(const Truth& truth, const ThermostatState& state);

private:
    Duration pid_decides_;
    std::int64_t steady_ms_ = 0;
    bool watches_ = false;
    UserSettings settings_;  // before the restart
    double before_c_ = 0.0;
    double may_move_c_ = 0.0;  // since the restart, by the PID itself
};

/// Checks one thermostat in every tick.
class RuleBook {
public:
    explicit RuleBook(const MemoryFixes& memory = {}) : memory_(memory) {}

    void check(const Truth& truth, const ThermostatState& state);

    [[nodiscard]] const std::vector<Violation>& violations() const { return violations_; }
    [[nodiscard]] bool broken(Rule rule) const {
        return std::ranges::find(violations_, rule, &Violation::rule) != violations_.end();
    }

private:
    static constexpr double kDrain = 0.1;

    void report(const Truth& truth, Rule rule, const std::string& text);
    void check_setpoint(const Truth& truth, const ThermostatState& state);
    void check_expected(const Truth& truth, const ThermostatState& state);
    void check_substitute(const Truth& truth, const ThermostatState& state);
    void check_memory(const Truth& truth, const ThermostatState& state);
    void check_outside_value(const Truth& truth, const ThermostatState& state);
    void check_lockouts(const Truth& truth, const ThermostatState& state);
    [[nodiscard]] bool falls_fast(std::int64_t now_ms, float room_c);
    void check_room(const Truth& truth, const ThermostatState& state);
    void check_frost(const Truth& truth, const ThermostatState& state);
    void check_boost(const Truth& truth);
    void check_hot_water(const Truth& truth);
    void check_fluttering(const Truth& truth, const ThermostatState& state);

    std::vector<Violation> violations_;

    MessageRules messages_;
    KeptIntegral kept_integral_;
    MemoryRule memory_;
    BoundsModel bounds_;
    ShortBurnPause short_burn_pause_;
    BurnerRest burner_rest_;
    bool rests_ = false;  // by burner protection, and it may
    Level too_little_heat_{kDrain};
    Level too_much_heat_{kDrain};
    Level frost_{kDrain};
    Duration boosted_;
    std::deque<std::int64_t> heating_starts_ms_;
    bool heating_ = false;
    Duration expected_;
    std::uint8_t expected_kind_ = 0;
    std::uint8_t expected_rule_ = 0;
    double expected_flow_c_ = 0.0;
    Duration room_state_;  // for so long the sensor counts as failed, or as good
    bool room_failed_ = false;
    Duration locked_out_;
    Duration window_;
    Duration hybrid_asked_;
    std::int64_t fall_checked_ms_ = 0;
    float fall_from_c_ = 0.0F;
    int drops_ = 0;
};

}  // namespace ot3::sim
