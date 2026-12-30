#include "ot3/time_zone.h"

#include <doctest/doctest.h>

#include <cstdint>
#include <cstdlib>
#include <ctime>

#include "ot3/calendar.h"

namespace {

using ot3::TimeZone;

constexpr std::int64_t kYear2024S = 1704067200;
constexpr std::int64_t kYear2040S = 2208988800;

/// What the C library of the PC makes of the same rule, as local seconds.
std::int64_t local_of_library(std::int64_t unix_s) {
    const std::time_t time = unix_s;
    std::tm parts{};
    localtime_r(&time, &parts);
    return unix_s + parts.tm_gmtoff;
}

TEST_CASE("time zones: the same as the C library in 16 years") {
    for (const char* rule :
         {"UTC0", "CET-1CEST,M3.5.0,M10.5.0/3", "EST5EDT,M3.2.0,M11.1.0", "EST5EDT", "AEST-10AEDT,M10.1.0,M4.1.0/3",
          "NZST-12NZDT,M9.5.0,M4.1.0/3", "IST-5:30", "<+0330>-3:30", "<-03>3<-02>,M3.5.0/-2,M10.5.0/-1",
          "LHST-10:30LHDT-11,M10.1.0,M4.1.0", "IST-1GMT0,M10.5.0,M3.5.0/1", "AAA0BBB,J60/0,J300/5:30:10",
          "AAA0BBB,J59/0,J300", "AAA3BBB1,59,300/26", "IST-2IDT,M3.4.4/26,M10.5.0", "AAA+4BBB+3,J2/0,J364/23"}) {
        CAPTURE(rule);
        const auto zone = TimeZone::parse(rule);
        REQUIRE(zone.has_value());
        setenv("TZ", rule, 1);
        tzset();
        constexpr std::int64_t kStepS = 1787;  // a prime number, so that every time of the day comes
        std::int64_t different = 0;
        std::int64_t not_back = 0;
        for (std::int64_t unix_s = kYear2024S; unix_s < kYear2040S; unix_s += kStepS) {
            const std::int64_t local_s = zone->local_from_unix(unix_s);
            different += local_s == local_of_library(unix_s) ? 0 : 1;
            const std::int64_t back_s = zone->unix_from_local(local_s);
            // Of a time that comes twice the second one is meant.
            not_back += back_s == unix_s || (back_s > unix_s && zone->local_from_unix(back_s) == local_s) ? 0 : 1;
        }
        CHECK(different == 0);
        CHECK(not_back == 0);
    }
}

TEST_CASE("time zones: the hours around the changes") {
    const auto zone = TimeZone::parse("CET-1CEST,M3.5.0,M10.5.0/3");
    REQUIRE(zone.has_value());
    constexpr std::int64_t kSpring = 1774746000;  // 2026-03-29 01:00 UTC
    constexpr std::int64_t kAutumn = 1792890000;  // 2026-10-25 01:00 UTC
    constexpr std::int64_t kHour = 3600;
    CHECK(zone->local_from_unix(kSpring - 1) == kSpring - 1 + kHour);
    CHECK(zone->local_from_unix(kSpring) == kSpring + (2 * kHour));
    CHECK(zone->local_from_unix(kAutumn - 1) == kAutumn - 1 + (2 * kHour));
    CHECK(zone->local_from_unix(kAutumn) == kAutumn + kHour);
    // 02:00 to 02:59 is missing in spring: it becomes 03:00 to 03:59.
    CHECK(zone->unix_from_local(kSpring + kHour) == kSpring);
    CHECK(zone->unix_from_local(kSpring + (2 * kHour) - 1) == kSpring + kHour - 1);
    CHECK(zone->unix_from_local(kSpring + (2 * kHour)) == kSpring);
    // 02:00 to 02:59 comes twice in autumn: the second one.
    CHECK(zone->unix_from_local(kAutumn + kHour) == kAutumn);
    CHECK(zone->unix_from_local(kAutumn + kHour - 1) == kAutumn - kHour - 1);
}

TEST_CASE("time zones: no rule") {
    for (const char* text : {"",
                             "CET",
                             "C1",
                             "CE-1",
                             "<CET-1",
                             "CET-",
                             "CET-25",
                             "CET-1:60",
                             "CET-1:0:60",
                             "CET-1:",
                             "Europe/Vienna",
                             "CET-1CEST,",
                             "CET-1CEST,M3.5.0",
                             "CET-1CEST,M3.5.0,",
                             "CET-1CEST,M13.5.0,M10.5.0",
                             "CET-1CEST,M0.5.0,M10.5.0",
                             "CET-1CEST,M3.6.0,M10.5.0",
                             "CET-1CEST,M3.5.7,M10.5.0",
                             "CET-1CEST,M3.5,M10.5.0",
                             "CET-1CEST,M3,M10.5.0",
                             "CET-1CEST,J0,J5",
                             "CET-1CEST,366,5",
                             "CET-1CEST,M3.5.0/168,M10.5.0",
                             "CET-1CEST,M3.5.0,M10.5.0x",
                             "CET-1CEST-x,M3.5.0,M10.5.0",
                             "CET-1,M3.5.0,M10.5.0",
                             "CET-1CEST,99999999999999999999,5"}) {
        CAPTURE(text);
        CHECK_FALSE(TimeZone::parse(text).has_value());
    }
}

TEST_CASE("days") {
    CHECK(ot3::day_of(0) == 0);
    CHECK(ot3::day_of(-1) == -1);
    CHECK(ot3::day_of(86399) == 0);
    CHECK(ot3::weekday_of(0) == 4);
    CHECK(ot3::weekday_of(-5) == 6);
    CHECK(TimeZone().local_from_unix(5) == 5);
}

}  // namespace
