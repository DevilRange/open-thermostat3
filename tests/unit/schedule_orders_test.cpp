// B159: holds and setpoints that come just after a point of the schedule (docs/design-decisions.md, 55).
#include <doctest/doctest.h>

#include <algorithm>
#include <cstdint>
#include <optional>
#include <random>
#include <string>
#include <vector>

#include "schedule_house.h"
#include "settings_original.h"

namespace {

using namespace ot3::test;
using ot3::schedule::HoldMode;
using ot3::schedule::ScheduleDeviations;
using ot3::settings::Id;
using ot3::settings::Refusal;

constexpr const char* kDay6And22 = R"({"mo":[{"t":"06:00","v":21},{"t":"22:00","v":16}],"su":[{"t":"22:00","v":16}]})";
constexpr std::int64_t kSix = kMonday + (6 * kHour);
constexpr const char* kAway = R"({"mode":"away","minutes":10})";
constexpr const char* kBoost = R"({"mode":"boost","minutes":5})";
constexpr const char* kOff = R"({"mode":"off"})";

/// Runs since 05:50 with a pass in each second and a check at :00, :20 and :40, or so much later; the setpoint is 16.
class Morning : public House {
public:
    explicit Morning(const ScheduleDeviations& fixes, std::int64_t checks_later_s = 0)
        : House(fixes, kSix - (10 * kMinute) + checks_later_s, kDay6And22) {
        pass_every_s = 1;
        set_room(16.0F);
    }
    /// The next pass is the one of this second after 06:00, so an order comes before it.
    void run_to(std::int64_t second) { run_until(kSix + second); }
};

constexpr ScheduleDeviations kLate = all_but(&ScheduleDeviations::point_applied_in_time);

TEST_CASE("B159: without an order the point is there in its second") {
    for (const bool fixed : {true, false}) {
        CAPTURE(fixed);
        Morning house(fixed ? ScheduleDeviations{} : kLate);
        house.run_to(0);
        CHECK(house.room_setpoint() == 16.0F);
        house.run_to(1);  // after the pass at 06:00:00
        CHECK(house.room_setpoint() == (fixed ? 21.0F : 16.0F));
        house.run_to(22);
        CHECK(house.room_setpoint() == 21.0F);
    }
}

TEST_CASE("B159: a hold goes back to the point that came before it, a boost adds to it, a setpoint replaces it") {
    for (const std::int64_t second : {-1, 0, 1, 3, 19, 21, 45}) {
        for (const bool early : {false, true}) {
            CAPTURE(second);
            CAPTURE(early);
            const bool is_after = second >= 0 || early;
            const auto prepare = [second, early](Morning& house) {
                house.settings.set<Id::OptStart>(early);
                house.settings.set<Id::MaxPreheatMin>(5);
                house.room_c = 18.0F;
                house.run_to(second);
            };
            Morning away(ScheduleDeviations{});
            prepare(away);
            CHECK(away.request(kAway) == Refusal::None);
            CHECK(away.room_setpoint() == 16.0F);
            away.run_to(11 * kMinute);
            CHECK(away.hold().mode() == HoldMode::Off);
            CHECK(away.room_setpoint() == 21.0F);

            Morning boost(ScheduleDeviations{});
            prepare(boost);
            CHECK(boost.request(kBoost) == Refusal::None);
            CHECK(boost.room_setpoint() == (is_after ? 23.0F : 18.0F));
            boost.run_to(6 * kMinute);
            CHECK(boost.room_setpoint() == 21.0F);

            Morning other(ScheduleDeviations{});
            prepare(other);
            other.set_room(18.0F);
            CHECK(other.room_setpoint() == 18.0F);
            other.run_to(kHour);
            CHECK(other.room_setpoint() == (second >= 0 ? 18.0F : 21.0F));
        }
    }
}

TEST_CASE("B159: the original puts back the value from before the point") {
    Morning away(kLate);
    away.run_to(3);
    CHECK(away.request(kAway) == Refusal::None);
    away.run_to(11 * kMinute);
    CHECK(away.room_setpoint() == 16.0F);
    Morning other(kLate);
    other.run_to(3);
    other.set_room(18.0F);
    other.run_to(kMinute);
    CHECK(other.room_setpoint() == 21.0F);
}

TEST_CASE("B159: a hold that ends just before the point does not take it away") {
    for (const char* end : {kOff, "setpoint", "cool"}) {
        CAPTURE(end);
        Morning house(ScheduleDeviations{});
        const std::string how = end;
        house.pass_every_s = 5;  // the pass after the end comes only when the time of the point is over
        house.run_to(-kMinute);
        if (how == "cool") {
            REQUIRE(house.settings.set(Id::ChMode, "cool"));
        } else {
            CHECK(house.request(kAway) == Refusal::None);
        }
        house.run_to(0);
        house.clock_s -= 2;
        if (how == "cool") {
            REQUIRE(house.settings.set(Id::ChMode, "heat"));
        } else if (how == "setpoint") {
            house.set_room(19.0F);
        } else {
            CHECK(house.request(end) == Refusal::None);
        }
        house.clock_s += 4;
        house.run(30);
        CHECK(house.hold().mode() == HoldMode::Off);
        CHECK(house.room_setpoint() == 21.0F);
    }
}

TEST_CASE("B159: a hold ends 2 s before the point, a setpoint comes 2 s after it and stays") {
    Morning house(ScheduleDeviations{});
    house.run_to(-12);
    CHECK(house.request(kAway) == Refusal::None);
    house.run_to(-2);
    CHECK(house.request(kOff) == Refusal::None);
    house.clock_s += 4;  // without a pass in between
    house.set_room(19.0F);
    house.run(2 * kMinute);
    CHECK(house.room_setpoint() == 19.0F);
}

TEST_CASE("B159: one hold ends 2 s before the point, the next one begins 3 s after it") {
    Morning house(ScheduleDeviations{});
    house.run_to(-12);
    CHECK(house.request(kAway) == Refusal::None);
    house.run_to(-2);
    CHECK(house.request(kOff) == Refusal::None);
    CHECK(house.room_setpoint() == 16.0F);
    house.run_to(3);
    CHECK(house.request(kBoost) == Refusal::None);
    CHECK(house.room_setpoint() == 23.0F);
    house.run_to(6 * kMinute);
    CHECK(house.room_setpoint() == 21.0F);
}

TEST_CASE("B159: an order also finds what a restart, switching on or a new text has to apply") {
    constexpr const char* kOther = R"({"mo":[{"t":"06:00","v":20},{"t":"22:00","v":16}]})";
    for (const char* change : {"restart", "long restart", "on", "text"}) {
        for (const bool with_hold : {false, true}) {
            CAPTURE(change);
            CAPTURE(with_hold);
            const std::string what = change;
            Morning house(ScheduleDeviations{});
            house.run_to(what == "on" ? -kMinute : -30);
            if (what == "restart") {
                house.restart(kMinute);
            } else if (what == "long restart") {
                house.restart(6 * kMinute);  // the point is too long ago to be found by the search
            } else if (what == "on") {
                house.settings.set<Id::ScheduleEn>(false);
                house.run_to(kMinute);
                house.settings.set<Id::ScheduleEn>(true);
            } else {
                house.run_to(kMinute);
                REQUIRE(house.settings.set(Id::Schedule, kOther));
            }
            const float point_c = what == "text" ? 20.0F : 21.0F;
            house.run(3);
            if (with_hold) {
                CHECK(house.request(kBoost) == Refusal::None);
                CHECK(house.room_setpoint() == point_c + 2.0F);
            } else {
                house.set_room(18.0F);
            }
            house.run(kHour);
            CHECK(house.room_setpoint() == (with_hold ? point_c : 18.0F));
        }
    }
}

TEST_CASE("B159: an early start in the last seconds before the point does not bring it back over a setpoint") {
    int early_starts = 0;
    int lost = 0;
    for (std::int64_t checks_later_s = 0; checks_later_s < 20; ++checks_later_s) {
        for (std::int64_t cold_s = -25; cold_s < 0; ++cold_s) {
            for (const std::int64_t order_s : {1, 3, 10, 19}) {
                Morning house(ScheduleDeviations{}, checks_later_s);
                house.settings.set<Id::OptStart>(true);
                house.room_c = 21.5F;
                house.run_to(cold_s);
                house.room_c = 18.0F;  // a window was opened
                house.run_to(0);
                early_starts += house.room_setpoint() == 21.0F ? 1 : 0;
                house.run_to(order_s);
                house.set_room(19.0F);
                house.run(kMinute);
                lost += house.room_setpoint() != 19.0F ? 1 : 0;
            }
        }
    }
    CHECK(early_starts > 0);
    CHECK(lost == 0);
}

TEST_CASE("B159: nothing is applied without a clock, in the mode cool and with the schedule off") {
    for (const char* reason : {"clock", "cool", "off"}) {
        CAPTURE(reason);
        const std::string why = reason;
        Morning house(ScheduleDeviations{});
        if (why == "clock") {
            house.clock_is_set = false;
        } else if (why == "cool") {
            REQUIRE(house.settings.set(Id::ChMode, "cool"));
        } else {
            house.settings.set<Id::ScheduleEn>(false);
        }
        house.run_to(3);
        house.set_room(18.0F);
        house.run(kMinute);
        CHECK(house.room_setpoint() == 18.0F);
    }
}

TEST_CASE("B159: a point just after a short hold or a short time in the mode cool comes in its second") {
    for (const char* pause : {"hold", "cool"}) {
        for (std::int64_t end_s = -20; end_s < 0; ++end_s) {
            CAPTURE(pause);
            CAPTURE(end_s);
            const bool is_hold = pause == std::string_view("hold");
            constexpr std::int64_t kCheckAfterThePointS = 7;
            Morning house(ScheduleDeviations{}, kCheckAfterThePointS);
            house.run_to(end_s - 10);
            if (is_hold) {
                CHECK(house.request(kBoost) == Refusal::None);
            } else {
                REQUIRE(house.settings.set(Id::ChMode, "cool"));
            }
            house.run_to(end_s);
            if (is_hold) {
                CHECK(house.request(kOff) == Refusal::None);
            } else {
                REQUIRE(house.settings.set(Id::ChMode, "heat"));
            }
            house.run_to(0);
            CHECK(house.room_setpoint() == 16.0F);
            house.run_to(1);
            CHECK(house.room_setpoint() == 21.0F);
        }
    }
}

/// What the rule says: a point has its effect in its second, whatever comes after it finds it applied.
struct Rule {
    float base_c = 16.0F;
    std::optional<float> hold_c;
    std::int64_t hold_until_s = 0;

    [[nodiscard]] float setpoint() const { return hold_c.value_or(base_c); }
};

constexpr const char* kEveryHour =
    R"({"mo":[{"t":"00:00","v":17},{"t":"01:00","v":21},{"t":"02:00","v":18},{"t":"03:00","v":22},{"t":"04:00","v":19}]})";
constexpr float kHourly[] = {17.0F, 21.0F, 18.0F, 22.0F, 19.0F};

void give_order(House& house, Rule& rule, std::uint32_t kind) {
    if (kind < 3) {
        const float value_c = 23.0F + static_cast<float>(kind);
        house.set_room(value_c);
        if (rule.hold_c != value_c) {  // the setpoint of the hold is no other one
            rule.base_c = value_c;
            rule.hold_c.reset();
        }
    } else if (kind == 3) {
        CHECK(house.request(kOff) == Refusal::None);
        rule.hold_c.reset();
    } else if (kind == 4 && !rule.hold_c.has_value()) {
        CHECK(house.request(R"({"mode":"boost","minutes":2})") == Refusal::None);
        rule.hold_c = rule.base_c + 2.0F;
        rule.hold_until_s = house.clock_s + (2 * kMinute);
    } else {
        CHECK(house.request(R"({"mode":"away","minutes":1})") == Refusal::None);
        rule.hold_c = 16.0F;
        rule.hold_until_s = house.clock_s + kMinute;
    }
}

TEST_CASE("B159: random orders around the points, against the rule") {
    std::mt19937 random(159);
    std::uint32_t orders = 0;
    for (int day = 0; day < 40; ++day) {
        const std::uint32_t order_every_s = day % 2 == 0 ? 20 : 8;  // the second one also has pauses of a few seconds
        House house({}, kMonday + (50 * kMinute) + static_cast<std::int64_t>(random() % 20), kEveryHour);
        house.pass_every_s = 1;
        house.set_room(16.0F);
        Rule rule;
        while (house.clock_s < kMonday + (4 * kHour) + (5 * kMinute)) {
            const std::int64_t second = (house.clock_s - kMonday) % kHour;
            if (second == 0) {
                rule.base_c = kHourly[(house.clock_s - kMonday) / kHour];
            }
            const bool is_near = second < 45 || second > kHour - 45;
            if (is_near && random() % order_every_s == 0) {
                give_order(house, rule, static_cast<std::uint32_t>(random() % 7));
                ++orders;
            }
            if (rule.hold_c.has_value() && house.clock_s >= rule.hold_until_s) {
                rule.hold_c.reset();
            }
            house.run(1);
            const std::int64_t now_s = house.clock_s - 1;
            if (house.room_setpoint() != rule.setpoint()) {
                CAPTURE(day);
                CAPTURE(now_s - kMonday);
                REQUIRE(house.room_setpoint() == rule.setpoint());
            }
        }
    }
    CHECK(orders > 500);
}

}  // namespace
