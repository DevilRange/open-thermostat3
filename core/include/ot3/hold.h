#pragma once

#include <cstdint>
#include <optional>
#include <string_view>

#include "ot3/plan_storage.h"
#include "ot3/schedule_deviations.h"
#include "ot3/schedule_text.h"
#include "ot3/settings.h"
#include "ot3/settings_refusal.h"
#include "ot3/storage.h"

namespace ot3::schedule {

enum class HoldMode : std::uint8_t { Off, Boost, Away, Vacation };  // the numbers are stored

/// The name in `/hold` and in the status messages (spec 03c, 4.4 and 4.7).
[[nodiscard]] std::string_view text_of(HoldMode mode);

inline constexpr std::uint32_t kMostHoldMinutes = 129600;  // 90 days

struct HoldRequest {
    HoldMode mode = HoldMode::Off;       ///< Off ends a hold
    std::optional<float> temperature_c;  ///< nothing: boost 2 K more than now, away 16, vacation FrostTemp
    std::uint32_t minutes = 0;           ///< 0: boost 60 minutes, the others without an end; at most kMostHoldMinutes
};

/// A request that was sent, or why it is refused.
struct SentHold {
    settings::Refusal refusal = settings::Refusal::None;
    HoldRequest request;  ///< only if it is not refused
};

/// The body of `/hold` (spec 03c, 4.4). It is refused if the mode is missing or unknown, and see
/// ScheduleDeviations::broken_json_refused (json_break() with JsonReading::SlipsAllowed tells the place) and
/// hold_numbers_checked. To end a hold the mode is enough, the rest is not looked at.
[[nodiscard]] SentHold read_hold_request(std::string_view text, const ScheduleDeviations& fixes);

/// Boost, away and vacation: replaces the room setpoint until an end time and then puts the right one back (spec 03b,
/// 4.5). The storage of the original is the namespace `ot-hold`; a hold goes on after a restart.
class Hold {
public:
    explicit Hold(const ScheduleDeviations& fixes) : fixes_(fixes) {}

    /// Takes over a hold from before the restart. Missing entries do not end it: the temperature then is the room
    /// setpoint, the setpoint from before is the temperature, and a time is unknown.
    void load(const settings::Settings& settings, const PlanStorage& storage);

    /// In the mode cool there is no hold: nothing happens, and the request is refused, see
    /// ScheduleDeviations::refused_hold_told.
    [[nodiscard]] settings::Refusal request(const HoldRequest& wanted, settings::Settings& settings,
                                            const PlanStorage& storage, std::int64_t unix_s);

    /// Call it after a setpoint from outside, see ScheduleDeviations::setpoint_ends_hold_at_once.
    void notice_setpoint(settings::Settings& settings, const PlanStorage& storage, std::int64_t unix_s);

    /// Call it in every pass of the main loop.
    void pass(settings::Settings& settings, const PlanStorage& storage, std::uint32_t now_ms, std::int64_t unix_s);

    /// Only while there is a hold: the value of a point from before it is the one that comes back at the end. A point
    /// from during the hold is left out, because the end looks for it anyway. The value is limited at once: a restart
    /// would take one that is too high for a damaged one (docs/design-decisions.md, 59).
    void replace_previous(const Point& point, const settings::Settings& settings, const PlanStorage& storage);

    [[nodiscard]] HoldMode mode() const { return mode_; }
    [[nodiscard]] float temperature_c() const { return temperature_c_; }
    /// End as Unix time; 0 = no end, or not known yet because the clock is not set.
    [[nodiscard]] std::int64_t until_s() const { return until_s_; }
    /// Seconds until the end, as of the last pass or request. Nothing without a hold, for one without an end, and as
    /// long as the end cannot be known: the clock is not set, and the hold comes from the original.
    [[nodiscard]] std::optional<std::uint32_t> left_s() const;
    /// False while the storage refuses the hold or its end: then a restart ends the hold, or brings the ended one back.
    /// It is tried again every 15 minutes. For the page, beside Settings::not_stored(). Always true without
    /// ScheduleDeviations::target_stored_at_once.
    [[nodiscard]] bool is_stored() const { return is_stored_; }
    /// For the log: the stored setpoint from before the hold cannot be used, and another one is in its place.
    [[nodiscard]] bool is_previous_unusable() const { return is_previous_unusable_; }

private:
    [[nodiscard]] float target_of(const HoldRequest& wanted, const settings::Settings& settings) const;
    void set_target_back(settings::Settings& settings, std::int64_t unix_s) const;
    void start(const HoldRequest& wanted, float target_c, settings::Settings& settings, std::int64_t unix_s);
    void end(bool put_back, settings::Settings& settings, const PlanStorage& storage, std::int64_t unix_s);
    [[nodiscard]] float setpoint_after(const settings::Settings& settings, std::int64_t unix_s) const;
    void follow_limits(settings::Settings& settings, const PlanStorage& storage, std::int64_t unix_s);
    [[nodiscard]] bool has_other_setpoint(settings::Settings& settings, const PlanStorage& storage,
                                          std::int64_t unix_s);
    void count_down(const PlanStorage& storage, std::uint32_t now_ms, std::int64_t unix_s);
    [[nodiscard]] bool is_over(std::int64_t unix_s) const;

    // hold_storage.cpp
    [[nodiscard]] std::optional<std::uint32_t> stored_time_left(Storage& ours) const;
    void limit_in_use(const settings::Settings& settings);
    void load_time_left(Storage& ours);
    void save_time_left(Storage& ours) const;
    [[nodiscard]] bool save_values(const PlanStorage& storage) const;
    [[nodiscard]] bool save(const PlanStorage& storage) const;
    void save_changes(const PlanStorage& storage) const;
    [[nodiscard]] bool store_target(settings::Settings& settings, const PlanStorage& storage) const;
    [[nodiscard]] bool store_none(settings::Settings& settings, const PlanStorage& storage, std::int64_t unix_s) const;
    void store_new(bool may_store, settings::Settings& settings, const PlanStorage& storage);
    void store_end(settings::Settings& settings, const PlanStorage& storage);
    void store_again(settings::Settings& settings, const PlanStorage& storage, std::uint32_t now_ms,
                     std::int64_t unix_s);

    ScheduleDeviations fixes_;
    HoldMode mode_ = HoldMode::Off;
    float temperature_c_ = 0.0F;
    std::optional<float> stored_temperature_c_;  ///< as long as the start has limited only the one in use
    float previous_c_ = 0.0F;                    ///< the room setpoint before the hold
    std::int64_t until_s_ = 0;                   ///< 0 = no end
    std::int64_t started_s_ = 0;                 ///< 0 = unknown, the clock was not set
    std::uint32_t pending_s_ = 0;                ///< duration that begins when the clock is set
    std::optional<std::uint32_t> last_pass_ms_;
    std::optional<std::uint32_t> left_s_;      ///< at most so much uptime until the end; nothing = no end or unknown
    std::optional<std::uint32_t> counted_ms_;  ///< until then the uptime was taken off left_s_
    std::uint32_t left_saved_ms_ = 0;
    std::int64_t clock_s_ = 0;                 ///< Unix time of the last pass or request; 0 = the clock was not set
    bool is_stored_ = true;                    ///< see is_stored()
    bool is_previous_unusable_ = false;        ///< see is_previous_unusable()
    std::optional<std::uint32_t> refused_ms_;  ///< while it is not stored: the time of the last try
};

}  // namespace ot3::schedule
