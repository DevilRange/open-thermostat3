#include "ot3/hold.h"

#include <doctest/doctest.h>

#include <limits>
#include <string>
#include <utility>

#include "ot3/settings_effects.h"
#include "plan_in_memory.h"
#include "settings_original.h"

namespace {

using namespace ot3::schedule;
using ot3::settings::Id;
using ot3::settings::Refusal;
using ot3::test::kScheduleAsTheOriginal;
using ot3::test::PlanInMemory;

constexpr std::int64_t kNoon = 1767614400;  // Monday 2026-01-05 12:00 UTC

struct Bench {
    bool request(const char* body) {
        const SentHold sent = read_hold_request(body, {});
        REQUIRE(sent.refusal == Refusal::None);
        return hold.request(sent.request, settings, storage, unix_s) == Refusal::None;
    }
    /// One pass so many milliseconds after the request.
    void pass(std::uint32_t now_ms) { hold.pass(settings, storage, start_ms + now_ms, unix_s + (now_ms / 1000)); }
    [[nodiscard]] float room_setpoint() const { return settings.get<Id::RoomSp>(); }

    ot3::settings::Settings settings;
    PlanInMemory storage;
    Hold hold{ScheduleDeviations{}};
    std::uint32_t start_ms = 0;
    std::int64_t unix_s = kNoon;
};

TEST_CASE("requests") {
    const SentHold sent = read_hold_request(R"({"mode":"vacation","temp":12.5,"minutes":1440})", {});
    CHECK(sent.refusal == Refusal::None);
    CHECK(sent.request.mode == HoldMode::Vacation);
    CHECK(sent.request.temperature_c == 12.5F);
    CHECK(sent.request.minutes == 1440);
    for (const char* body : {"", "{}", R"({"mode":"Boost"})", R"({"mode":1})", R"({"mode":"holiday"})", "[]"}) {
        CAPTURE(body);
        CHECK(read_hold_request(body, {}).refusal == (*body == '\0' ? Refusal::BrokenJson : Refusal::HoldMode));
        CHECK(read_hold_request(body, kScheduleAsTheOriginal).refusal == Refusal::HoldMode);
    }
}

TEST_CASE("names of the modes") {
    CHECK(text_of(HoldMode::Off) == "off");
    CHECK(text_of(HoldMode::Boost) == "boost");
    CHECK(text_of(HoldMode::Away) == "away");
    CHECK(text_of(HoldMode::Vacation) == "vacation");
}

TEST_CASE("ends in the second it is due, also across the wrap of the counter") {
    Bench bench;
    bench.start_ms = std::numeric_limits<std::uint32_t>::max() - 30000;
    CHECK(bench.request(R"({"mode":"boost","minutes":1})"));
    CHECK(bench.hold.temperature_c() == 23.0F);
    CHECK(bench.hold.until_s() == kNoon + 60);
    for (std::uint32_t now_ms = 0; now_ms < 60000; now_ms += 100) {
        bench.pass(now_ms);
    }
    CHECK(bench.hold.mode() == HoldMode::Boost);
    bench.pass(60000);
    CHECK(bench.hold.mode() == HoldMode::Off);
    CHECK(bench.hold.until_s() == 0);
    CHECK(bench.room_setpoint() == 21.0F);
}

TEST_CASE("B37: without a clock no part of a second is lost between the passes") {
    Bench bench;
    bench.unix_s = 0;
    CHECK(bench.request(R"({"mode":"boost","minutes":10})"));
    std::uint32_t now_ms = 0;
    for (; now_ms < 598000; now_ms += 1500) {
        bench.pass(now_ms);
    }
    CHECK(bench.hold.mode() == HoldMode::Boost);
    for (; now_ms < 603000; now_ms += 1500) {
        bench.pass(now_ms);
    }
    CHECK(bench.hold.mode() == HoldMode::Off);
}

TEST_CASE("looks once a second") {
    Bench bench;
    CHECK(bench.request(R"({"mode":"away"})"));
    bench.pass(0);
    bench.settings.set<Id::RoomSp>(19.0F);
    bench.pass(999);
    CHECK(bench.hold.mode() == HoldMode::Away);
    bench.pass(1000);
    CHECK(bench.hold.mode() == HoldMode::Off);
    CHECK(bench.room_setpoint() == 19.0F);
}

TEST_CASE("a temperature beyond the range of a float: in the original the limits catch it") {
    constexpr const char* kHot = R"({"mode":"away","temp":1e39})";
    CHECK(read_hold_request(kHot, {}).refusal == Refusal::HoldTemperature);
    CHECK(read_hold_request(kHot, kScheduleAsTheOriginal).request.temperature_c ==
          std::numeric_limits<float>::infinity());
    ot3::settings::Settings settings;
    PlanInMemory storage;
    Hold hold{kScheduleAsTheOriginal};
    for (const auto& [body, limit_c] : {std::pair(kHot, 30.0F), std::pair(R"({"mode":"away","temp":-1e39})", 5.0F)}) {
        CHECK(hold.request(read_hold_request(body, kScheduleAsTheOriginal).request, settings, storage, kNoon) ==
              Refusal::None);
        CHECK(settings.get<Id::RoomSp>() == limit_c);
    }
}

TEST_CASE("temperature: only one that was sent is rounded") {
    Bench bench;
    CHECK(bench.request(R"({"mode":"away","temp":17.26})"));
    CHECK(bench.room_setpoint() == 17.3F);
    CHECK(bench.request(R"({"mode":"off"})"));
    bench.settings.set<Id::RoomSp>(20.55F);
    CHECK(bench.request(R"({"mode":"boost"})"));
    CHECK(bench.room_setpoint() == 22.55F);
    bench.settings.set<Id::FrostTemp>(7.25F);
    CHECK(bench.request(R"({"mode":"vacation"})"));
    CHECK(bench.room_setpoint() == 7.25F);
}

TEST_CASE("limits the wrong way round, as the original could store them") {
    struct Case {
        float before_c;
        const char* body;
        float setpoint_c;
    };
    for (const Case& run : {
             Case{21.0F, R"({"mode":"away","temp":17})", 25.0F},
             Case{21.0F, R"({"mode":"away","temp":29})", 25.0F},
             Case{21.0F, R"({"mode":"boost"})", 25.0F},
             Case{24.0F, R"({"mode":"boost"})", 20.0F},
         }) {
        CAPTURE(run.body);
        CAPTURE(run.before_c);
        Bench bench;
        bench.hold = Hold{kScheduleAsTheOriginal};
        bench.settings.set<Id::RoomSp>(run.before_c);
        bench.settings.set<Id::RoomSpMin>(25);
        bench.settings.set<Id::RoomSpMax>(20);
        CHECK(bench.request(run.body));
        CHECK(bench.room_setpoint() == run.setpoint_c);
    }
}

TEST_CASE("B60: limits the wrong way round do not move a running hold") {
    Bench bench;
    bench.settings.set<Id::RoomSpMin>(25);
    bench.settings.set<Id::RoomSpMax>(15);
    CHECK(bench.request(R"({"mode":"away","temp":17})"));
    const float setpoint_c = bench.room_setpoint();
    for (std::uint32_t pass = 0; pass < 3; ++pass) {
        ot3::settings::put_right(bench.settings, {});
        bench.pass(pass * 1000);
        CHECK(bench.hold.mode() == HoldMode::Away);
        CHECK(bench.room_setpoint() == setpoint_c);
    }
}

TEST_CASE("temperature of a vacation that names none: the one for frost") {
    Bench bench;
    bench.settings.set<Id::FrostTemp>(8.0F);
    CHECK(bench.request(R"({"mode":"vacation"})"));
    CHECK(bench.room_setpoint() == 8.0F);
    CHECK(bench.hold.until_s() == 0);
}

TEST_CASE("mode cool: no hold, and a running one ends") {
    Bench bench;
    CHECK(bench.request(R"({"mode":"away"})"));
    REQUIRE(bench.settings.set(Id::ChMode, "cool"));
    bench.pass(0);
    CHECK(bench.hold.mode() == HoldMode::Off);
    CHECK(bench.room_setpoint() == 21.0F);
    CHECK_FALSE(bench.request(R"({"mode":"away"})"));
    CHECK(bench.request(R"({"mode":"off"})"));
    CHECK(bench.hold.mode() == HoldMode::Off);
    CHECK(bench.room_setpoint() == 21.0F);
}

TEST_CASE("the setpoint that comes back is limited too") {
    Bench bench;
    bench.settings.set<Id::RoomSp>(28.0F);
    CHECK(bench.request(R"({"mode":"away"})"));
    bench.settings.set<Id::RoomSpMax>(24);
    CHECK(bench.request(R"({"mode":"off"})"));
    CHECK(bench.room_setpoint() == 24.0F);
    CHECK(bench.request(R"({"mode":"boost"})"));
    bench.settings.set<Id::RoomSpMax>(30);
    bench.settings.set<Id::RoomSpMin>(25);
    CHECK(bench.request(R"({"mode":"off"})"));
    CHECK(bench.room_setpoint() == 25.0F);
}

/// A hold as it is stored, and what a restart makes of it.
struct Stored {
    Bench& after_restart() {
        bench.hold.load(bench.settings, bench.storage);
        CHECK(bench.storage.written.empty());
        return bench;
    }
    Stored() {
        bench.storage.put("mode", std::uint8_t{2});
        bench.storage.put("temp", 16.0F);
        bench.storage.put("revert", 21.0F);
        bench.settings.set<Id::RoomSp>(17.0F);
    }
    Bench bench;
};

TEST_CASE("a stored hold with an unknown mode is none") {
    Stored stored;
    stored.bench.storage.put("mode", std::uint8_t{4});
    CHECK(stored.after_restart().hold.mode() == HoldMode::Off);
}

TEST_CASE("a stored number that is not finite counts as missing, unless the correction is off") {
    constexpr float kInfinity = std::numeric_limits<float>::infinity();
    Stored stored;
    stored.bench.storage.put("temp", kInfinity);
    Bench& bench = stored.after_restart();
    CHECK(bench.hold.temperature_c() == 17.0F);
    Hold original{kScheduleAsTheOriginal};
    original.load(bench.settings, bench.storage);
    CHECK(original.temperature_c() == kInfinity);

    Stored before;
    before.bench.storage.put("revert", std::numeric_limits<float>::quiet_NaN());
    Bench& other = before.after_restart();
    CHECK(other.request(R"({"mode":"off"})"));
    CHECK(other.room_setpoint() == 16.0F);
}

TEST_CASE("a stored hold with missing entries goes on") {
    Stored without_temperature;
    without_temperature.bench.storage.entries.erase("temp");
    without_temperature.bench.storage.put("until", kNoon + 600);
    Bench& bench = without_temperature.after_restart();
    CHECK(bench.hold.temperature_c() == 17.0F);  // the room setpoint
    bench.pass(599'000);
    CHECK(bench.hold.mode() == HoldMode::Away);
    bench.pass(600'000);
    CHECK(bench.hold.mode() == HoldMode::Off);
    CHECK(bench.room_setpoint() == 21.0F);

    Stored without_setpoint_before;
    without_setpoint_before.bench.storage.entries.erase("revert");
    Bench& other = without_setpoint_before.after_restart();
    CHECK(other.request(R"({"mode":"off"})"));
    CHECK(other.room_setpoint() == 16.0F);
}

TEST_CASE("every kind of hold survives a restart") {
    for (const std::string mode : {"boost", "away", "vacation"}) {
        CAPTURE(mode);
        Bench bench;
        CHECK(bench.request((R"({"mode":")" + mode + R"("})").c_str()));
        Hold restarted{ScheduleDeviations{}};
        restarted.load(bench.settings, bench.storage);
        CHECK(text_of(restarted.mode()) == mode);
        CHECK(restarted.temperature_c() == bench.hold.temperature_c());
        CHECK(restarted.until_s() == bench.hold.until_s());
    }
}

TEST_CASE("the start of a hold survives a restart: a schedule point from before it does not count at the end") {
    Bench bench;
    bench.settings.set<Id::ScheduleEn>(true);
    REQUIRE(bench.settings.set(Id::Tz, "UTC0"));
    REQUIRE(bench.settings.set(Id::Schedule, R"({"mo":[{"t":"06:00","v":18}]})"));
    CHECK(bench.request(R"({"mode":"away"})"));
    bench.hold = Hold{ScheduleDeviations{}};
    bench.hold.load(bench.settings, bench.storage);
    CHECK(bench.request(R"({"mode":"off"})"));
    CHECK(bench.room_setpoint() == 21.0F);
}

TEST_CASE("a hold from before the clock was set runs its full time after a restart") {
    Bench bench;
    bench.unix_s = 100;
    CHECK(bench.request(R"({"mode":"boost","minutes":5})"));
    CHECK(bench.hold.until_s() == 0);
    Hold restarted{ScheduleDeviations{}};
    restarted.load(bench.settings, bench.storage);
    restarted.pass(bench.settings, bench.storage, 0, kNoon);
    CHECK(restarted.until_s() == kNoon + 300);
    CHECK(bench.storage.number<std::uint32_t>("pend") == 0U);
}

TEST_CASE("the clock counts from 2025 on") {
    constexpr std::int64_t kYear2025S = 1735689600;
    Bench bench;
    bench.unix_s = kYear2025S - 1;
    CHECK(bench.request(R"({"mode":"boost","minutes":5})"));
    CHECK(bench.hold.until_s() == 0);
    bench.unix_s = kYear2025S;
    CHECK(bench.request(R"({"mode":"boost","minutes":5})"));
    CHECK(bench.hold.until_s() == kYear2025S + 300);
}

TEST_CASE("a hold with an unknown start takes any point of the schedule") {
    Bench bench;
    bench.settings.set<Id::ScheduleEn>(true);
    REQUIRE(bench.settings.set(Id::Tz, "UTC0"));
    REQUIRE(bench.settings.set(Id::Schedule, R"({"mo":[{"t":"06:00","v":18}]})"));
    CHECK(bench.request(R"({"mode":"away"})"));
    CHECK(bench.request(R"({"mode":"off"})"));
    CHECK(bench.room_setpoint() == 21.0F);  // the point was before the hold
    bench.unix_s = 100;
    CHECK(bench.request(R"({"mode":"away"})"));
    CHECK(bench.request(R"({"mode":"off"})"));
    CHECK(bench.room_setpoint() == 21.0F);  // still no clock
    CHECK(bench.request(R"({"mode":"away"})"));
    bench.unix_s = kNoon;
    CHECK(bench.request(R"({"mode":"off"})"));
    CHECK(bench.room_setpoint() == 18.0F);
}

TEST_CASE("a hold that begins with a wrong clock has an unknown start, and the schedule counts from 2017 on") {
    constexpr std::int64_t kNoonIn2020 = 1578312000;  // Monday 2020-01-06 12:00 UTC
    constexpr std::int64_t kNoonIn2016 = 1452513600;  // Monday 2016-01-11 12:00 UTC
    for (const std::int64_t clock_s : {kNoonIn2020, kNoonIn2016}) {
        CAPTURE(clock_s);
        Bench bench;
        bench.settings.set<Id::ScheduleEn>(true);
        REQUIRE(bench.settings.set(Id::Tz, "UTC0"));
        REQUIRE(bench.settings.set(Id::Schedule, R"({"mo":[{"t":"06:00","v":18}]})"));
        bench.unix_s = clock_s;
        CHECK(bench.request(R"({"mode":"away"})"));
        CHECK(bench.request(R"({"mode":"off"})"));
        CHECK(bench.room_setpoint() == (clock_s == kNoonIn2020 ? 18.0F : 21.0F));
    }
}

TEST_CASE("a stored end does not count before the clock is set") {
    Stored stored;
    stored.bench.storage.put("until", std::int64_t{5});
    Bench& bench = stored.after_restart();
    bench.settings.set<Id::RoomSp>(16.0F);
    bench.unix_s = 100;
    bench.pass(0);
    CHECK(bench.hold.mode() == HoldMode::Away);
    bench.unix_s = kNoon;
    bench.pass(1000);
    CHECK(bench.hold.mode() == HoldMode::Off);
}

TEST_CASE("a schedule point in the second in which the hold begins came before it") {
    Bench bench;
    REQUIRE(bench.settings.set(Id::Tz, "UTC0"));
    bench.settings.set<Id::ScheduleEn>(true);
    for (const char* time : {"12:00", "12:01"}) {
        CAPTURE(time);
        REQUIRE(bench.settings.set(Id::Schedule, std::string(R"({"mo":[{"t":")") + time + R"(","v":18}]})"));
        bench.unix_s = kNoon;
        CHECK(bench.request(R"({"mode":"away"})"));
        bench.unix_s = kNoon + 60;
        CHECK(bench.request(R"({"mode":"off"})"));
        CHECK(bench.room_setpoint() == (std::string(time) == "12:00" ? 21.0F : 18.0F));
    }
}

TEST_CASE("a hold goes on if it cannot be stored") {
    Bench bench;
    bench.storage.broken_keys = {"mode", "temp"};
    CHECK(bench.request(R"({"mode":"boost"})"));
    CHECK(bench.room_setpoint() == 23.0F);
    CHECK(bench.hold.mode() == HoldMode::Boost);
}

}  // namespace
