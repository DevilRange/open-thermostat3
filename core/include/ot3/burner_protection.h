#pragma once

#include <cstdint>
#include <optional>

#include "ot3/burner_hold_limit.h"
#include "ot3/burner_report.h"
#include "ot3/burner_room_watch.h"
#include "ot3/control_settings.h"
#include "ot3/ot_answers.h"
#include "ot3/pid.h"

namespace ot3::control {

/// The three numbers of a level of burner protection, with the user's own ones in their place.
struct ProtectionLevel {
    std::uint32_t rest_ms = 0;  ///< R, from the last flame, after a short burn
    float limit_k = 0.0F;       ///< C, the comfort limit: when the room is this much too cool, nothing is held back
    float margin_k = 0.0F;      ///< M, how much more than its lower bound the PID has to ask for after a short burn
};
/// Nothing if the protection is off or the level is unknown.
[[nodiscard]] std::optional<ProtectionLevel> protection_level(const BurnerProtectionSettings& settings);

/// When burner protection steps aside, besides what it sees itself.
struct ProtectionConditions {
    bool heating_enabled = false;  ///< `ch_enable`
    bool manual = false;           ///< also the fail-safe after a sensor failure
    bool calibrating = false;
    bool link_lost = false;
    bool status_is_old = false;  ///< no ID 0 for more than 30 s
    bool boiler_fault = false;
    bool boiler_cools = false;              ///< ID 3; then it is a heat pump
    bool builtin_sensor_stands_in = false;  ///< F01
    bool early_start = false;               ///< the schedule is warming up early
};

/// What burner protection sees in one control pass.
struct ProtectionPass {
    std::uint32_t now_ms = 0;
    Algorithm algorithm = Algorithm::Pid;
    float wanted_c = 0.0F;  ///< what the algorithm asks for, before the limits
    float flow_c = 0.0F;    ///< after them; 10 or less = no heat wanted
    float lowest_c = 0.0F;  ///< the bounds of the PID (F10, rule 1)
    float highest_c = 0.0F;
    float target_c = 0.0F;
    float room_c = 0.0F;                         ///< filtered; NaN = unknown
    float switch_on_k = defaults::kBandBottomK;  ///< `HysteresisBot`
    float switch_off_k = defaults::kBandTopK;    ///< `HysteresisTop`
    link::BurnBits boiler;
    ProtectionConditions conditions;
};

/// Beside the answer, for the display part alone. Neither the rules nor the hard limit read them.
struct ProtectionNotes {
    /// What has just taken away a reason to hold back. If several have, the first of these.
    enum class Release : std::uint8_t { None, TargetRaised, RoomTooCool, RestOver, EnoughDemand };

    AsideCase aside = AsideCase::None;
    Release release = Release::None;
    bool resting = false;
    bool has_margin = false;               ///< the PID works, so the next two count
    bool at_margin = false;                ///< it asks for enough
    std::int16_t room_limit_tenths_c = 0;  ///< the room temperature at which the comfort limit is reached
    float starts_at_c = 0.0F;
    std::uint32_t rest_left_ms = 0;   ///< only while `resting`
    std::uint32_t limit_left_ms = 0;  ///< until the hard limit gives heat back
    std::uint32_t aside_left_ms = 0;  ///< only with AsideCase::RoomCoolsTooFast
};

/// Burner protection, docs/features/F05-burner-protection.md: lets the burner rest after a short burn and, with the
/// PID, waits until a little more heat is needed. It can only answer "hold back" or "do not". In doubt it does not.
class BurnerProtection {
public:
    /// Once per control pass, directly after the limits, only while it is switched on. True: no heating in this pass.
    [[nodiscard]] bool holds_back(const ProtectionPass& pass, const ProtectionLevel& level, ProtectionNotes& notes);

private:
    /// All of it goes back to these start values when it steps aside. So the first heat after a start is not held back.
    struct Rules {
        bool asking = true;  ///< heat was let through in the last pass
        bool resting = false;
        bool after_water = false;
        bool heat_before = false;   ///< the control wanted heat in the last pass
        bool cut_out = false;       ///< the boiler has ended a burn by itself since the control began to want heat
        bool lit = false;           ///< the burn, from its first flame until it has been off for 30 s
        bool burning = false;       ///< the part of it that a rest may follow: a raised target starts it anew
        bool is_long_burn = false;  ///< from 20 min on; marked, because the counter may wrap in a very long one
        bool burn_after_water = false;
        bool flame_is_off = false;  ///< but the burn is not over yet; then the next two are known
        bool by_boiler = false;
        bool no_margin = false;
        std::uint32_t rest_from_ms = 0;
        std::uint32_t lit_from_ms = 0;
        std::uint32_t burn_from_ms = 0;
        std::uint32_t flame_last_ms = 0;
        std::uint32_t water_last_ms = 0;
        std::uint32_t rest_part = 0;    ///< `f`, how much of the rest applies after the last burn, in 1/900000
        std::uint32_t margin_part = 0;  ///< `m`, the same for the margin
    };

    using Release = ProtectionNotes::Release;

    [[nodiscard]] bool cools_too_fast(const ProtectionPass& pass, const ProtectionLevel& level, float too_cool_k,
                                      bool steps_aside);
    Release follow_rules(const ProtectionPass& pass, const ProtectionLevel& level, float too_cool_k);
    void follow_hot_water(const ProtectionPass& pass);
    void follow_burn(const ProtectionPass& pass, const ProtectionLevel& level, float too_cool_k);
    void see_flame(std::uint32_t now_ms);
    void end_burn(const ProtectionLevel& level, float too_cool_k);
    [[nodiscard]] std::uint32_t rest_ms(const ProtectionLevel& level) const;
    [[nodiscard]] float starts_at_c(const ProtectionPass& pass, const ProtectionLevel& level) const;
    Release end_rest(const ProtectionPass& pass, const ProtectionLevel& level, float too_cool_k);
    bool take_raised_target(const ProtectionPass& pass, float too_cool_k);
    Release decide(const ProtectionPass& pass, const ProtectionLevel& level, float too_cool_k);
    void write_notes(const ProtectionPass& pass, const ProtectionLevel& level, ProtectionNotes& notes) const;

    Rules rules_;
    // Beside the rules, so that stepping aside for another reason clears neither of them.
    HoldLimit limit_;
    RoomWatch watch_;
    std::optional<float> last_target_c_;
    std::optional<std::uint32_t> last_pass_ms_;
};

}  // namespace ot3::control
