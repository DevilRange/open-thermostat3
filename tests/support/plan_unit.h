#pragma once

#include <doctest/doctest.h>

#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <string_view>

#include "cut_storage.h"
#include "ot3/room_schedule.h"
#include "ot3/settings_config.h"
#include "ot3/settings_storage.h"
#include "plan_in_memory.h"
#include "schedule_house.h"

namespace ot3::test {

inline constexpr int kNoCut = std::numeric_limits<int>::max();

/// A thermostat between two starts, with nothing but what the flash holds. One pass in each second.
class PlanUnit {
public:
    PlanUnit(PlanInMemory& flash, const schedule::ScheduleDeviations& fixes, std::int64_t clock_s)
        : holds_(flash, writes_left_),
          ours_(flash.ours, writes_left_),
          settings_storage_(flash.settings, writes_left_),
          clock_s_(clock_s),
          plan_(loaded(), {holds_, {settings_storage_, ours_}}, fixes) {}

    void run(std::int64_t seconds) {
        for (std::int64_t i = 0; i < seconds; ++i) {
            ++clock_s_;
            const std::uint32_t now_ms = ++uptime_s_ * 1000;
            plan_.pass(settings_, {.now_ms = now_ms,
                                   .unix_s = clock_s_,
                                   .room_c = 20.0F,
                                   .room_known = true,
                                   .on_fallback = false,
                                   .is_corrected = false,
                                   .outside_c = NAN});
            static_cast<void>(saver_.pass(settings_, {settings_storage_, ours_}, now_ms, {}));
        }
    }
    void request(schedule::HoldMode mode, std::uint32_t minutes = 0, std::optional<float> temperature_c = {}) {
        const schedule::HoldRequest wanted{.mode = mode, .temperature_c = temperature_c, .minutes = minutes};
        CHECK(plan_.request(wanted, settings_, clock_s_) == settings::Refusal::None);
    }
    void set_room(float value_c) { plan_.set_setpoint(value_c, settings_, clock_s_); }
    /// The lowest target that can be chosen moves the target with it, as the application does it.
    void raise_lowest(std::uint8_t lowest_c) {
        settings_.set<settings::Id::RoomSpMin>(lowest_c);
        settings_.set<settings::Id::RoomSp>(static_cast<float>(lowest_c));
    }
    /// A request of the page to /save-config.
    void save_config(std::string_view body) {
        CHECK(settings::save_config(settings_, body, {}).refusal == settings::Refusal::None);
    }
    void set_schedule(std::string_view text) { CHECK(settings_.set(settings::Id::Schedule, text)); }
    /// Everything after so many more writes is lost.
    void cut_after(int writes) { writes_left_ = writes; }

    [[nodiscard]] std::int64_t clock_s() const { return clock_s_; }
    [[nodiscard]] schedule::HoldMode mode() const { return plan_.hold().mode(); }
    [[nodiscard]] bool is_stored() const { return plan_.hold().is_stored(); }
    /// Whether the storage has refused the target in use, as far as the settings know.
    [[nodiscard]] bool is_target_refused() const { return settings_.not_stored()[index_of(settings::Id::RoomSp)]; }
    [[nodiscard]] float target_c() const { return settings_.get<settings::Id::RoomSp>(); }

private:
    const settings::Settings& loaded() {
        auto unusable = settings::load_settings(settings_, {settings_storage_, ours_}, {});
        unusable.reset(index_of(settings::Id::RoomSp));  // named if the last one stored lies outside newer limits
        CHECK(unusable.none());
        return settings_;
    }

    int writes_left_ = kNoCut;
    CutStorage holds_;
    CutStorage ours_;
    CutStorage settings_storage_;
    std::int64_t clock_s_;
    std::uint32_t uptime_s_ = 0;
    settings::Settings settings_;
    settings::Saver saver_;
    schedule::RoomSchedule plan_;
};

/// A hold, or none, and the target.
struct State {
    schedule::HoldMode mode;
    float target_c;
    bool operator==(const State&) const = default;
};

/// 20 degrees and a hold.
inline void begin(PlanUnit& unit, schedule::HoldMode mode, std::uint32_t minutes = 0) {
    unit.set_room(20.0F);
    unit.request(mode, minutes);
}

/// What is stored before the first start: 20 degrees, and on Monday 21 from 6:00 on and 16 from 22:00 on.
inline void fill(PlanInMemory& flash, bool schedule_on) {
    flash.settings.put_text("chMode", "heat");
    flash.settings.put_text("tz", "UTC0");
    flash.settings.put_text("schedule", R"({"mo":[{"t":"06:00","v":21},{"t":"22:00","v":16}]})");
    flash.settings.put("scheduleEn", static_cast<std::uint8_t>(schedule_on ? 1 : 0));
    flash.settings.put("optStart", std::uint8_t{0});
    flash.settings.put("roomSp", 20.0F);
}

}  // namespace ot3::test
