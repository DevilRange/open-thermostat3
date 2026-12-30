// B158: the numbers of a hold (docs/design-decisions.md, 54).
#include <doctest/doctest.h>

#include <string>

#include "schedule_house.h"
#include "settings_original.h"

namespace {

using namespace ot3::schedule;
using ot3::settings::Refusal;
using ot3::test::kScheduleAsTheOriginal;

SentHold away(const std::string& name, const std::string& value, const ScheduleDeviations& fixes) {
    return read_hold_request(R"({"mode":"away",")" + name + "\":" + value + "}", fixes);
}

TEST_CASE("B158: minutes as a number or as a text with a number") {
    struct Case {
        const char* sent;
        Refusal refusal;
        std::uint32_t minutes;
        std::uint32_t original;
    };
    for (const Case& run : {
             Case{"30", Refusal::None, 30, 30},
             Case{"0", Refusal::None, 0, 0},
             Case{"null", Refusal::None, 0, 0},
             Case{"\"30\"", Refusal::None, 30, 0},
             Case{"30.0", Refusal::None, 30, 0},
             Case{"\"30.0\"", Refusal::None, 30, 0},
             Case{"22.5", Refusal::None, 23, 0},
             Case{"0.4", Refusal::None, 1, 0},
             Case{"129600", Refusal::None, 129600, 129600},
             Case{"129601", Refusal::None, 129600, 129600},
             Case{"4294967295", Refusal::None, 129600, 129600},
             Case{"4294967296", Refusal::None, 129600, 0},
             Case{"1e400", Refusal::None, 129600, 0},
             Case{"-5", Refusal::HoldMinutesBelowZero, 0, 0},
             Case{"\"-0.1\"", Refusal::HoldMinutesBelowZero, 0, 0},
             Case{"\"\"", Refusal::HoldMinutes, 0, 0},
             Case{"\"x\"", Refusal::HoldMinutes, 0, 0},
             Case{"\"unavailable\"", Refusal::HoldMinutes, 0, 0},
             Case{"true", Refusal::HoldMinutes, 0, 0},
             Case{"[]", Refusal::HoldMinutes, 0, 0},
         }) {
        CAPTURE(run.sent);
        const SentHold sent = away("minutes", run.sent, {});
        CHECK(sent.refusal == run.refusal);
        CHECK(sent.request.minutes == run.minutes);
        const SentHold original = away("minutes", run.sent, kScheduleAsTheOriginal);
        CHECK(original.refusal == Refusal::None);
        CHECK(original.request.minutes == run.original);
    }
}

TEST_CASE("B158: the temperature as a number or as a text with a number") {
    CHECK(away("temp", "\"24\"", {}).request.temperature_c == 24.0F);
    CHECK_FALSE(away("temp", "\"24\"", kScheduleAsTheOriginal).request.temperature_c.has_value());
    CHECK(away("temp", "null", {}).refusal == Refusal::None);
    CHECK_FALSE(away("temp", "null", {}).request.temperature_c.has_value());
    for (const char* sent : {"\"\"", "\"x\"", "true", "[]", "{}", "\"21,5\"", "\"nan\""}) {
        CAPTURE(sent);
        CHECK(away("temp", sent, {}).refusal == Refusal::HoldTemperature);
        CHECK(away("temp", sent, kScheduleAsTheOriginal).refusal == Refusal::None);
    }
    // The temperature is looked at first.
    CHECK(read_hold_request(R"({"mode":"boost","temp":"x","minutes":-1})", {}).refusal == Refusal::HoldTemperature);
}

TEST_CASE("B158: a refused request leaves a running hold as it is, and ending one always works") {
    for (const char* mode : {"boost", "away", "vacation"}) {
        CAPTURE(mode);
        ot3::test::House house({}, ot3::test::kMonday, "{}");
        house.set_room(20.0F);
        const std::string start = std::string(R"({"mode":")") + mode + '"';
        CHECK(house.request(start + R"(,"temp":"18.5","minutes":"120"})") == Refusal::None);
        const std::int64_t until_s = house.hold().until_s();
        CHECK(until_s == house.clock_s + 7200);
        CHECK(house.request(start + R"(,"temp":"x"})") == Refusal::HoldTemperature);
        CHECK(house.request(start + R"(,"minutes":"x"})") == Refusal::HoldMinutes);
        CHECK(house.request(start + R"(,"minutes":-1})") == Refusal::HoldMinutesBelowZero);
        CHECK(house.hold().temperature_c() == 18.5F);
        CHECK(house.hold().until_s() == until_s);
        CHECK(house.request(R"({"mode":"off","temp":"x","minutes":-1})") == Refusal::None);
        CHECK(house.hold().mode() == HoldMode::Off);
        CHECK(house.room_setpoint() == 20.0F);
    }
}

}  // namespace
