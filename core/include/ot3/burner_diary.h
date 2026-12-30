#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "ot3/burner_protection.h"
#include "ot3/burner_report.h"

namespace ot3::control {

/// What burner protection did in a control pass.
struct ProtectionState {
    bool is_on = false;
    bool is_held_back = false;
    ProtectionNotes notes;  ///< only while it is on
};

/// The burns for the heating, counted whether burner protection (F05) is on or off. It finds them as rule 2 does, but
/// with marks of its own: neither stepping aside nor a raised target cuts a burn in two.
class HeatingBurns {
public:
    struct Burn {
        std::uint32_t seconds = 0;
        BurnEnd ended_by = BurnEnd::Boiler;
    };

    /// One control pass. `heat_was_sent`: the last pass asked the boiler for heat. True if a burn is over with this
    /// pass and counts for the day: from 15 s on, and not if it began within 10 minutes after hot water.
    [[nodiscard]] bool follow(std::uint32_t now_ms, std::uint32_t step_ms, const link::BurnBits& boiler,
                              bool heat_was_sent);
    [[nodiscard]] Burn last() const { return {last_s_, last_ended_by_}; }  ///< also one that does not count

private:
    std::uint32_t last_s_ = 0;
    std::uint32_t since_start_ms_ = 0;
    std::uint32_t length_ms_ = 0;  // up to the last flame
    std::uint32_t flame_last_ms_ = 0;
    std::uint32_t water_last_ms_ = 0;
    BurnEnd last_ended_by_ = BurnEnd::Boiler;
    BurnEnd ended_by_ = BurnEnd::Boiler;
    bool burning_ = false;
    bool flame_is_off_ = false;  // for less than 30 s
    bool began_after_water_ = false;
    bool after_water_ = false;  // not longer than 10 minutes ago
};

/// Counts of the last 24 full hours. The running hour joins them when it is full; a burn or a pause belongs to the
/// hour in which it ends. A count of an hour stops at 255.
class BurnerHours {
public:
    struct EndedPause {
        std::uint32_t held_s = 0;
        PauseEnd end = PauseEnd::RestOver;
    };
    struct Sums {
        std::uint32_t burn_s = 0;
        std::uint32_t paused_s = 0;
        std::uint16_t burns = 0;
        std::uint16_t pauses = 0;
        std::uint16_t raised = 0;  ///< ended by a raised target
    };

    void pass(std::uint32_t step_ms);
    void count_burn(std::uint32_t seconds);
    void count_pause(const EndedPause& pause);
    [[nodiscard]] Sums sums() const;
    [[nodiscard]] std::uint8_t full_hours() const { return full_; }

private:
    /// As Sums, for one hour.
    struct Hour {
        std::uint32_t burn_s = 0;
        std::uint16_t paused_s = 0;
        std::uint8_t burns = 0;
        std::uint8_t pauses = 0;
        std::uint8_t raised = 0;
    };
    static constexpr std::size_t kFullHours = 24;

    std::array<Hour, kFullHours + 1> hours_{};  // [0] is running, then the newest first
    std::uint32_t running_ms_ = 0;
    std::uint8_t full_ = 0;
};

/// The display part of burner protection (F05): turns what the protection has done into one report. It decides nothing,
/// and nobody who decides reads it. It is not part of the controller, so that the device can keep it in the external
/// memory. ESP-IDF fills that with zeros at a start, so the device has to construct it there.
class BurnerDiary {
public:
    /// Once per control pass, after the protection.
    void follow(const ProtectionPass& pass, const ProtectionState& present);
    /// For tests and the simulated house: the last pass.
    [[nodiscard]] const ProtectionState& state() const { return state_; }
    [[nodiscard]] BurnerReport report() const;

private:
    struct Pause {
        bool is_open = false;
        bool is_shown = false;  // longer than 30 s
        bool is_resting = false;
        bool is_below_margin = false;  // or was so less than 2 minutes ago
        PauseReason reason = PauseReason::LowDemand;
        PauseUntil until_is = PauseUntil::EndOfRest;
        ProtectionNotes::Release release = ProtectionNotes::Release::None;  // the last one
        BurnEnd burn_ended_by = BurnEnd::Boiler;
        std::uint16_t burn_minutes = 0;
        std::uint32_t start_s = 0;
        std::uint32_t held_ms = 0;
        std::uint32_t gap_ms = 0;        // without heat wanted
        std::uint32_t at_margin_ms = 0;  // without a break
        std::uint32_t until_s = 0;
        std::uint32_t rest_until_s = 0;
        std::int16_t asks_tenths_c = 0;
        std::int16_t asked_at_start_tenths_c = 0;
        std::int16_t starts_at_tenths_c = 0;
        std::int16_t started_at_tenths_c = 0;  // the same at the start of the pause
        std::int16_t room_limit_tenths_c = 0;
    };

    void advance_clock(std::uint32_t step_ms);
    void follow_burns(const ProtectionPass& pass, std::uint32_t step_ms);
    void follow_pause(const ProtectionPass& pass, bool is_held_back, const ProtectionNotes& notes,
                      std::uint32_t step_ms);
    void begin_pause(const ProtectionPass& pass, const ProtectionNotes& notes);
    void hold(const ProtectionPass& pass, const ProtectionNotes& notes, std::uint32_t step_ms);
    void follow_margin(const ProtectionNotes& notes, std::uint32_t step_ms);
    void foresee_end(const ProtectionNotes& notes);
    void end_pause(PauseEnd end);
    void keep_pause(PauseEnd end);
    [[nodiscard]] std::uint32_t second_after(std::uint32_t span_ms) const;
    [[nodiscard]] BurnerHint hint(const BurnerHours::Sums& sums) const;
    [[nodiscard]] BurnerPhase phase() const;

    HeatingBurns burns_;
    BurnerHours hours_;
    Pause pause_;
    std::array<PauseRecord, BurnerReport::kMostPauses> pauses_{};  // the newest first
    std::uint8_t pause_count_ = 0;
    ProtectionState state_;
    bool heat_was_sent_ = false;
    bool flame_seen_ = false;
    bool ch_active_seen_ = false;
    bool has_passed_ = false;  // `last_pass_ms_` counts
    std::uint16_t part_of_second_ms_ = 0;
    std::uint32_t now_s_ = 0;
    std::uint32_t aside_since_s_ = 0;
    std::uint32_t requested_ms_ = 0;  // heat was asked for, since the start
    std::uint32_t last_pass_ms_ = 0;
};

}  // namespace ot3::control
