// The rest after a short burn (docs/features/F05-burner-protection.md) in the task `OT` of the device program:
// settings, flame and hot water reach the rules, and the words for the boiler follow them. The rules are tested in
// tests/unit.
#include <doctest/doctest.h>

#include <cstdint>
#include <functional>
#include <vector>

#include "boiler_part.h"
#include "burner_log.h"
#include "cases/boiler_bench.h"
#include "ot3/burner_report.h"
#include "ot3/ot_data_id.h"
#include "ot3/ot_frame.h"

namespace {

using ot3::app::BoilerInput;
using ot3::control::Algorithm;
using ot3::control::AsideCase;
using ot3::control::BurnerHint;
using ot3::control::BurnerPhase;
using ot3::control::BurnerReport;
using ot3::control::HeatingMode;
using ot3::device_test::BoilerBench;

constexpr std::uint8_t kOff = 0;
constexpr std::uint8_t kFewStarts = 3;
constexpr std::uint32_t kMinuteMs = 60'000;
constexpr std::uint16_t kHeats = 0x030A;       // ID 0 of a boiler whose flame burns for the heating
constexpr std::uint16_t kHeatsWater = 0x030C;  // the same for the tap
constexpr std::uint16_t kNoFlame = 0x0302;
constexpr std::uint16_t kIdle = 0x0300;
constexpr float kTargetC = 21.0F;

/// A boiler part at work, and the words that it has sent.
class House {
public:
    House(BoilerBench& bench, std::uint8_t level, Algorithm algorithm = Algorithm::Pid) : bench_(bench) {
        input_.orders.revision = 1;
        input_.orders.mode = {.ch_enable = true};
        input_.orders.outside_c = 5.0F;
        auto& heating = input_.orders.heating;
        heating.mode = HeatingMode::Heat;
        heating.algorithm = algorithm;
        heating.room_setpoint_c = kTargetC;
        heating.pid = {.kp = 20.0F, .ki = 0.0F};
        heating.pid_floor_c = 37.0F;
        heating.room_filter_factor = 1.0F;
        heating.burner_protection.level = level;
        input_.orders.hot_water.setpoint_c = 48.0F;
        set_room(kTargetC - 0.05F);
    }

    void set_room(float room_c) {
        input_.orders.room = {.raw_c = room_c, .valid = true};
        ++input_.orders.revision;
        bench_.part.tell(input_);
    }
    void run(std::uint16_t boiler_status, std::uint32_t milliseconds) {
        bench_.values[ot3::link::data_id::kStatus] = boiler_status;
        const std::vector<std::uint32_t> more = bench_.work_until(bench_.now_ms + milliseconds);
        words.insert(words.end(), more.begin(), more.end());
    }
    /// Heat is asked for, the flame burns for so long, and then the boiler stops by itself.
    void burn(std::uint32_t milliseconds) {
        run(kHeats, milliseconds);
        run(kNoFlame, 75'000);  // the end of the burn is certain after 30 s, and a pause is told after 30 s more
    }
    [[nodiscard]] bool asks_for_heat() const { return bench_.part.state().flow_target_c > 10.0F; }
    /// As the main loop works it out for the log.
    [[nodiscard]] float too_cool_k() const {
        const ot3::app::BoilerState state = bench_.part.state();
        return state.room_target_c - state.room_filtered_c;
    }
    [[nodiscard]] BurnerReport report() const {
        BurnerReport report;
        bench_.part.read_burner_report(report);
        return report;
    }

    std::vector<std::uint32_t> words;

private:
    BoilerBench& bench_;
    BoilerInput input_;
};

void with_house(std::uint8_t level, Algorithm algorithm, const std::function<void(House&)>& body) {
    BoilerBench::run({}, [&](BoilerBench& bench) {
        House house(bench, level, algorithm);
        body(house);
    });
}

/// Without what may differ (F05, "Hot water"): the heating bit of ID 0, the data of ID 1, and both parity bits.
std::vector<std::uint32_t> masked(std::vector<std::uint32_t> words) {
    constexpr std::uint32_t kParity = 0x80000000U;
    constexpr std::uint32_t kHeatingBit = 0x00000100U;
    constexpr std::uint32_t kData = 0x0000FFFFU;
    for (std::uint32_t& word : words) {
        const std::uint8_t id = ot3::link::parse_word(word).data_id;
        if (id == ot3::link::data_id::kStatus) {
            word &= ~(kParity | kHeatingBit);
        } else if (id == ot3::link::data_id::kFlowSetpoint) {
            word &= ~(kParity | kData);
        }
    }
    return words;
}

}  // namespace

TEST_CASE("F05 on: after a short burn no heat is asked for until the room is too cool; off: it goes on at once") {
    with_house(kFewStarts, Algorithm::Pid, [](House& house) {
        house.run(kIdle, kMinuteMs);
        CHECK(house.asks_for_heat());  // the first heat after a start is never held back
        house.burn(2 * kMinuteMs);
        CHECK_FALSE(house.asks_for_heat());
        const BurnerReport report = house.report();
        CHECK(report.phase == BurnerPhase::Resting);
        CHECK(report.pause.burn_minutes == 2);
        CHECK(report.pause.burn_ended_by == ot3::control::BurnEnd::Boiler);
        house.run(kIdle, 20 * kMinuteMs);
        CHECK_FALSE(house.asks_for_heat());
        house.set_room(kTargetC - 0.2F);
        house.run(kIdle, kMinuteMs);
        CHECK(house.asks_for_heat());
        CHECK(house.report().pauses.front().end == ot3::control::PauseEnd::RoomTooCool);
    });
    with_house(kOff, Algorithm::Pid, [](House& house) {
        house.run(kIdle, kMinuteMs);
        house.burn(2 * kMinuteMs);
        CHECK(house.asks_for_heat());
        house.run(kIdle, 60 * kMinuteMs);
        CHECK_FALSE(house.report().is_on);
        CHECK(house.report().day.heating_starts == 1);  // counted all the same, to compare with
    });
}

TEST_CASE(
    "F05 in Hybrid: it stands aside, the words are those without it, and Hybrid's own pause holds the start back") {
    std::vector<std::uint32_t> sent;
    for (const std::uint8_t level : {kOff, kFewStarts}) {
        with_house(level, Algorithm::Hybrid, [&](House& house) {
            house.set_room(kTargetC - 1.0F);
            house.run(kIdle, 10 * kMinuteMs);
            CHECK(house.asks_for_heat());
            house.burn(kMinuteMs);  // shorter than Hybrid's shortest burn
            CHECK_FALSE(house.asks_for_heat());
            house.run(kIdle, 3 * kMinuteMs);
            CHECK_FALSE(house.asks_for_heat());
            CHECK(house.report().is_on == (level != kOff));
            CHECK(house.report().aside == (level != kOff ? AsideCase::Hybrid : AsideCase::None));
            house.run(kIdle, 15 * kMinuteMs);
            CHECK(house.asks_for_heat());
            CHECK((sent.empty() || sent == house.words));
            sent = house.words;
        });
    }
}

TEST_CASE(
    "F05 on: hot water during a rest and before one; every word but the wish for heat is the same as without it") {
    std::vector<std::uint32_t> sent;
    for (const std::uint8_t level : {kOff, kFewStarts}) {
        with_house(level, Algorithm::Pid, [&](House& house) {
            house.run(kIdle, kMinuteMs);
            house.burn(2 * kMinuteMs);
            house.run(kHeatsWater, 5 * kMinuteMs);
            CHECK(house.asks_for_heat() == (level == kOff));  // a rest goes on
            house.set_room(kTargetC - 0.2F);
            house.run(kIdle, kMinuteMs);
            house.set_room(kTargetC - 0.05F);
            house.run(kHeats, 2 * kMinuteMs);
            house.run(kHeatsWater, 2 * kMinuteMs);  // the tap ends this burn
            house.run(kNoFlame, 5 * kMinuteMs);
            CHECK(house.asks_for_heat());  // so no rest follows
            const std::vector<std::uint32_t> words = masked(house.words);
            CHECK((sent.empty() || sent == words));
            sent = words;
        });
    }
}

TEST_CASE("F05 on: a boiler that never reports a flame gets no rest, and after 2 h of heat the report says so") {
    with_house(kFewStarts, Algorithm::Pid, [](House& house) {
        for (int minute = 0; minute < 119; ++minute) {
            house.run(minute % 10 < 2 ? kNoFlame : kIdle, kMinuteMs);
            REQUIRE(house.asks_for_heat());
        }
        CHECK(house.report().hint == BurnerHint::None);
        house.run(kIdle, 2 * kMinuteMs);
        CHECK(house.report().hint == BurnerHint::NoFlameReported);
        CHECK(house.asks_for_heat());
        CHECK(house.report().pause_count == 0);
    });
}

TEST_CASE(
    "F05 on: a room that falls too far after two rests is left alone for a day, and the log says how cool it was") {
    with_house(kFewStarts, Algorithm::Pid, [](House& house) {
        ot3::app::BurnerLog log;
        for (int number = 0; number < 2; ++number) {
            house.set_room(kTargetC - 0.05F);
            house.run(kIdle, kMinuteMs);
            house.burn(2 * kMinuteMs);
            house.run(kIdle, kMinuteMs);
            CHECK(house.report().phase == BurnerPhase::Resting);
            house.set_room(kTargetC - 0.2F);
            house.run(kIdle, kMinuteMs);
            CHECK(house.report().aside == AsideCase::None);
            house.set_room(kTargetC - 0.3F);
            house.run(kIdle, kMinuteMs);
        }
        const BurnerReport report = house.report();
        CHECK(report.aside == AsideCase::RoomCoolsTooFast);
        CHECK(report.aside_until_s == report.since_s + 86'400);
        CHECK(log.follow(report, house.too_cool_k()).view() ==
              "Burner protection: left alone for 24 h, the room got 0.3 K too cool after a pause");
        house.set_room(kTargetC - 0.05F);
        house.burn(2 * kMinuteMs);
        CHECK(house.asks_for_heat());
    });
}
