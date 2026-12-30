#pragma once

#include <cstdint>
#include <optional>

#include "ot3/deviations.h"
#include "ot3/ot_boiler.h"
#include "ot3/ot_dhw_boost.h"
#include "ot3/ot_frame.h"

namespace ot3::link {

/// Puts a value in the boiler right that we have changed before: due until the boiler acknowledges it, at most three
/// attempts. A write is an attempt only if the boiler refuses or ignores it; one that is lost on the way does not
/// count.
class Correction {
public:
    void request();
    [[nodiscard]] bool is_due() const { return attempts_left_ > 0; }

    /// Each time a word with this data ID is built: answers to earlier ones no longer count.
    void on_new_word() { is_written_ = false; }
    /// After on_new_word(), if the word carries the right value.
    void on_written() { is_written_ = is_due(); }
    /// The boiler has answered the last word with this data ID, or ignored it. Counts only after on_written().
    void on_result(bool is_acknowledged);

private:
    std::uint8_t attempts_left_ = 0;
    bool is_written_ = false;
};

/// Decides what ID 56 carries: the user's hot-water setpoint or that of a boost (spec 02, 4.6; K15 in 9.1), within the
/// range of the boiler if it has told one (D7).
class DhwSetpointWriter {
public:
    explicit DhwSetpointWriter(const Deviations& deviations);

    /// Each time a word with ID 56 is built. Whole degrees to write; nothing if the boiler only lets us read.
    [[nodiscard]] std::optional<std::uint8_t> next_value(float own_setpoint_c, const DhwBoost& boost,
                                                         const BoilerModel& boiler, std::uint32_t now_ms);

    /// True while ID 56 is not to be sent.
    [[nodiscard]] bool is_left_out(bool dhw_enable, const DhwBoost& boost, const BoilerModel& boiler,
                                   std::uint32_t now_ms) const;

    void on_answer(const Frame& answer);
    /// The boiler does not answer a word with this data ID, see IgnoredWords.
    void on_ignored(std::uint8_t data_id);

private:
    Correction own_setpoint_again_;  ///< after a boost and after a start: the boiler keeps the value it got last
    bool may_be_left_out_;
    bool boost_never_lowers_;
};

/// Decides what ID 57 carries: read and write in turn, and when writing the user's highest flow setpoint (spec 02, 4.6,
/// and D4 in 9.1).
class ChLimitWriter {
public:
    explicit ChLimitWriter(const Deviations& deviations)
        : low_limit_is_none_(deviations.ch_max_10_is_none), restores_limit_(deviations.restore_ch_limit) {}

    /// Each time a word with ID 57 is built. Whole degrees to write, or nothing to read.
    [[nodiscard]] std::optional<std::uint8_t> next_value(std::uint8_t user_limit_c, const BoilerModel& boiler);

    void on_answer(const Frame& answer, std::uint8_t user_limit_c, const BoilerModel& boiler);
    /// The boiler does not answer a word with this data ID, see IgnoredWords.
    void on_ignored(std::uint8_t data_id);

    [[nodiscard]] bool is_write_turn() const { return is_write_turn_; }

    /// The user's limit that the boiler may still have from us, 0 = none. To be kept over a restart, because the user
    /// may have removed it just before (B79).
    [[nodiscard]] std::uint8_t limit_to_undo_c() const { return limit_to_undo_c_; }
    /// At start-up, or 0 for a new boiler. The boiler gets its own maximum back only if it still says this limit:
    /// another one is its own, and may protect a floor heating.
    void restore(std::uint8_t limit_c);

private:
    /// What we know about a limit of the user in the boiler.
    enum class UserLimit : std::uint8_t {
        None,
        FromBefore,  ///< from before the start; the boiler has not said yet whether it still has it
        InBoiler,
    };

    [[nodiscard]] bool is_limit(std::uint8_t user_limit_c, const BoilerModel& boiler) const;
    void on_limit_told(std::uint8_t limit_c);

    Correction boiler_maximum_again_;
    bool is_write_turn_ = false;
    UserLimit user_limit_ = UserLimit::None;
    std::uint8_t limit_to_undo_c_ = 0;
    bool low_limit_was_seen_ = false;  ///< corrected once is enough, whatever the boiler says afterwards
    bool low_limit_is_none_;
    bool restores_limit_;
};

}  // namespace ot3::link
