#pragma once

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <ctime>
#include <functional>
#include <map>
#include <optional>
#include <ostream>
#include <stdexcept>
#include <string>
#include <vector>

#include "../settings/settings_bench.h"
#include "json.h"
#include "memory_storage.h"
#include "ot3/hold.h"
#include "ot3/schedule.h"
#include "ot3/settings.h"
#include "ot3/settings_storage.h"
#include "vectors.h"

/// Runs schedule, hold and settings together, second by second, as the original's main loop did in the emulator.
namespace ot3::test {

inline constexpr const char* kZone = "CET-1CEST,M3.5.0,M10.5.0/3";
inline constexpr const char* kWeek =
    R"({"mo":[{"t":"06:00","v":21.5},{"t":"08:00","v":18},{"t":"17:00","v":22},{"t":"22:30","v":16}]})";

/// Unix time of a local time like "2026-01-05T07:59:30", the seconds may be missing. Calculated by the C library, so
/// that the time zones of the core are checked against something else.
inline std::int64_t unix_of(const std::string& local, const char* zone = kZone) {
    setenv("TZ", zone, 1);
    tzset();
    std::tm parts{};
    const char* rest = strptime(local.c_str(), "%Y-%m-%dT%H:%M", &parts);
    if (rest == nullptr || (*rest != '\0' && strptime(rest, ":%S", &parts) == nullptr)) {
        throw std::runtime_error("not a time: " + local);
    }
    parts.tm_isdst = -1;
    return std::mktime(&parts);
}

/// As in the vectors: "2026-01-05 Mon 08:00:10 CET".
inline std::string local_text(std::int64_t unix_s, const char* zone = kZone) {
    setenv("TZ", zone, 1);
    tzset();
    const std::time_t time = unix_s;
    std::tm parts{};
    char text[64];
    const std::size_t length = std::strftime(text, sizeof text, "%Y-%m-%d %a %H:%M:%S %Z", localtime_r(&time, &parts));
    return {text, length};
}

/// A line of `changes` in the vectors.
struct Change {
    std::int64_t second = 0;
    std::string local;  ///< empty without a clock
    std::string cause;
    float room_setpoint_c = 0.0F;
    int hold_mode = 0;

    bool operator==(const Change&) const = default;
};

inline std::ostream& operator<<(std::ostream& out, const Change& change) {
    return out << change.second << " s, " << change.local << ", " << change.cause << ", " << change.room_setpoint_c
               << ", hold " << change.hold_mode;
}

inline std::vector<Change> changes_of(const json::Value& list) {
    std::vector<Change> result;
    for (const json::Value& change : list.items()) {
        result.push_back({.second = change[0].integer<std::int64_t>(),
                          .local = change[1].is_null() ? "" : change[1].text(),
                          .cause = change[2].text(),
                          .room_setpoint_c = static_cast<float>(change[3].number()),
                          .hold_mode = change[4].integer<int>()});
    }
    return result;
}

inline void check_changes(const std::vector<Change>& actual, const std::vector<Change>& expected) {
    CHECK(actual.size() == expected.size());
    for (std::size_t i = 0; i < std::min(actual.size(), expected.size()); ++i) {
        CHECK(actual[i] == expected[i]);
    }
}

/// Puts settings into the storage in the form in which they are saved.
inline void store(FlashInMemory& storage, const json::Value& values) {
    settings::Settings changed;
    for (const auto& [key, value] : values.members()) {
        const settings::Id id = id_of(key);
        if (!changed.set(id, value_for(id, value))) {
            throw std::runtime_error("refused: " + key);
        }
    }
    settings::Saver saver;
    constexpr std::uint32_t kLongEnoughMs = 60000;
    (void)saver.pass(changed, storage, 0, kAsTheOriginal);
    (void)saver.pass(changed, storage, kLongEnoughMs, kAsTheOriginal);
}

class Bench {
public:
    /// What a user or a program does at a certain second, before the pass of that second.
    using Actions = std::multimap<std::int64_t, std::function<void(Bench&)>>;

    /// A start with what is stored. Without `unix_s` the clock is not set.
    Bench(FlashInMemory& settings_storage, FlashInMemory& hold_storage, std::optional<std::int64_t> unix_s)
        : settings_storage_(settings_storage), places_(hold_storage, settings_storage) {
        CHECK(settings::load_settings(settings, settings_storage_, kAsTheOriginal).none());
        hold.load(settings, places_);
        schedule.emplace(settings, places_, kScheduleAsTheOriginal);
        set_clock(unix_s.value_or(0));
        note("");
        changes.clear();
    }

    /// The clock shows this time in the current second.
    void set_clock(std::int64_t unix_s) { clock_ahead_s_ = unix_s - second_; }

    [[nodiscard]] std::int64_t unix_s() const { return second_ + clock_ahead_s_; }

    void request_hold(const std::string& body) {
        const schedule::SentHold sent = schedule::read_hold_request(body, kScheduleAsTheOriginal);
        if (sent.refusal != settings::Refusal::None) {
            throw std::runtime_error("not a hold: " + body);
        }
        answer = settings::text_of(hold.request(sent.request, settings, places_, unix_s()));
    }

    void run(std::int64_t seconds, std::int64_t pass_every_s, const Actions& actions = {}) {
        for (; second_ <= seconds; second_ += pass_every_s) {
            const auto [first, end] = actions.equal_range(second_);
            for (auto action = first; action != end; ++action) {
                action->second(*this);
            }
            note("by request");
            pass();
            note("by firmware");
        }
    }

    settings::Settings settings;
    std::optional<schedule::Schedule> schedule;
    schedule::Hold hold{kScheduleAsTheOriginal};
    std::vector<Change> changes;
    std::string_view answer;  ///< to the last request for a hold
    float room_c = 20.0F;
    float outside_c = NAN;

private:
    void pass() {
        const auto now_ms = static_cast<std::uint32_t>(second_ * 1000);
        hold.pass(settings, places_, now_ms, unix_s());
        schedule->pass(settings, hold, places_,
                       {.now_ms = now_ms,
                        .unix_s = unix_s(),
                        .room_c = room_c,
                        .room_known = true,
                        .on_fallback = false,
                        .is_corrected = false,
                        .outside_c = outside_c});
        (void)saver_.pass(settings, settings_storage_, now_ms, kAsTheOriginal);
    }

    void note(const std::string& cause) {
        constexpr std::int64_t kYear2001S = 1'000'000'000;
        const float setpoint_c = settings.get<settings::Id::RoomSp>();
        const int mode = static_cast<int>(hold.mode());
        if (setpoint_c != last_setpoint_c_ || mode != last_mode_) {
            changes.push_back({second_, unix_s() > kYear2001S ? local_text(unix_s()) : "", cause, setpoint_c, mode});
        }
        last_setpoint_c_ = setpoint_c;
        last_mode_ = mode;
    }

    FlashInMemory& settings_storage_;
    schedule::PlanStorage places_;
    settings::Saver saver_;
    std::int64_t second_ = 0;
    std::int64_t clock_ahead_s_ = 0;
    float last_setpoint_c_ = NAN;
    int last_mode_ = 0;
};

}  // namespace ot3::test
