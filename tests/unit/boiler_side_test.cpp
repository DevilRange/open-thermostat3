// The OpenTherm task as a whole: what link, control, legionella run and integral store pass to each other.
#include "ot3/boiler_side.h"

#include <doctest/doctest.h>

#include <utility>

#include "../ot_boiler_word.h"
#include "boiler_side_task.h"
#include "original_behaviour.h"
#include "ot3/ot_data_id.h"
#include "ot3/ot_frame.h"

namespace ot3 {
namespace {

using control::Algorithm;
using control::HeatingMode;
using control::LegionellaRun;
using link::MessageType;
using test::Task;

constexpr std::uint32_t kMinuteMs = 60'000;
constexpr control::LocalTime kLegionellaTime{.valid = true, .weekday = 2, .hour = 2, .day_of_year = 200};

TEST_CASE("boiler side: a cold room makes the words for heating") {
    Task task;
    (void)task.answer(MessageType::ReadAck, link::data_id::kBoilerConfiguration, 0x0100);
    const link::Frame status = task.next_word(link::data_id::kStatus);
    CHECK(link::high_byte(status.data) == 0x03);  // heating and hot water
    CHECK(task.side.granted_requests(task.now_ms, task.hybrid).heating);
    const link::Frame flow = task.next_word(link::data_id::kFlowSetpoint);
    CHECK(link::from_f88(flow.data) > 50.0F);
    CHECK(link::from_f88(task.next_word(link::data_id::kRoomSetpoint).data) == 21.0F);
    CHECK(link::from_f88(task.next_word(link::data_id::kRoomTemperature).data) == 20.0F);
}

TEST_CASE("boiler side: nothing is sent or restored before the first orders") {
    constexpr std::uint32_t kStoredIsWaitingMs = 20'000;
    Task task;
    const control::Orders orders = std::exchange(task.orders, {});
    for (std::uint32_t waited_ms = 0; waited_ms < kStoredIsWaitingMs; waited_ms += 1000) {
        const link::PassResult result = task.pass().link;
        CHECK_FALSE(result.sent.has_value());
        CHECK(result.sleep_ms > 0);
        CHECK(result.sleep_ms <= 500);
        const auto integral = task.integral_pass(0, 44.0F);
        CHECK_FALSE((integral.order.write_rtc || integral.order.publish));
    }
    task.orders = orders;
    task.orders.hot_water = {.enabled = false, .setpoint_c = 50.0F};
    CHECK(task.pass().link.sent.has_value());
    CHECK(task.side.link().settings.dhw_setpoint_c == 50.0F);
    CHECK(task.integral_pass(0, 44.0F).value == 44.0F);
}

TEST_CASE("boiler side: a word carries what the control pass just before it has decided") {
    Task task;
    (void)task.next_word(link::data_id::kBoilerTemperature);  // the flow setpoint comes next
    task.orders.mode = {.ch_enable = true, .manual = true, .manual_setpoint_c = 45.0F};
    task.change_settings();
    (void)task.answer(MessageType::ReadAck, link::data_id::kBoilerTemperature, 0);
    const auto sent = task.pass().link.sent;
    REQUIRE(sent.has_value());
    CHECK(sent->word == link::build_request(MessageType::WriteData, link::data_id::kFlowSetpoint, 0x2D00));
}

TEST_CASE("B13: ID 24 is left out until there has been a room temperature") {
    const auto count_room_words = [](Task& task) {
        int count = 0;
        for (int i = 0; i < 200; ++i) {
            const auto sent = task.pass().link.sent;
            const bool is_room =
                sent.has_value() && link::parse_word(sent->word).data_id == link::data_id::kRoomTemperature;
            count += is_room ? 1 : 0;
            (void)task.answer(MessageType::ReadAck, link::data_id::kPressure, 0);
        }
        return count;
    };
    Task original(test::as_the_original());
    Task fixed(test::only(&Deviations::works_without_room_value));
    original.orders.room = fixed.orders.room = {};
    CHECK(count_room_words(original) > 0);
    CHECK(count_room_words(fixed) == 0);
    fixed.orders.room = {.raw_c = 20.0F, .valid = true, .ready = true, .failed = false};
    CHECK(count_room_words(fixed) > 0);
}

TEST_CASE("B13: ID 24 never carries 0 degrees, whenever the first room temperature arrives") {
    constexpr int kWordsUntilEveryIdWasSent = 140;
    constexpr std::uint32_t kPassMs = 250;  // several words from one control pass to the next
    for (int before = 0; before < kWordsUntilEveryIdWasSent; ++before) {
        Task task;
        task.orders.room = {};
        int room_words = 0;
        for (int i = 0; i < before + kWordsUntilEveryIdWasSent; ++i) {
            if (i == before) {
                task.orders.room = {.raw_c = 20.0F, .valid = true, .ready = true, .failed = false};
            }
            const auto sent = task.pass(kPassMs).link.sent;
            REQUIRE(sent.has_value());
            const link::Frame word = link::parse_word(sent->word);
            if (word.data_id == link::data_id::kRoomTemperature) {
                CHECK(link::from_f88(word.data) == 20.0F);
                ++room_words;
            }
            (void)task.answer(MessageType::ReadAck, link::data_id::kPressure, 0);
        }
        CHECK(room_words > 0);
    }
}

TEST_CASE("boiler side: settings reach the link, and only when something has changed") {
    Task task;
    task.orders.boiler = {.master_id = 7, .max_modulation_percent = 60, .repeat_max_modulation = true};
    task.orders.hot_water.setpoint_c = 48.0F;
    task.orders.heating.ch_max_c = 55.9F;
    (void)task.pass();
    const link::LinkSettings& settings = task.side.link().settings;
    CHECK(settings.master_id == 7);
    CHECK(settings.max_modulation_percent == 60);
    CHECK(settings.repeat_max_modulation);
    CHECK(settings.dhw_setpoint_c == 48.0F);
    CHECK(settings.max_ch_setpoint_c == 55);
    (void)task.answer(MessageType::ReadAck, link::data_id::kDhwSetpoint, 0x3400);
    (void)task.pass();
    CHECK(settings.dhw_setpoint_c == 52.0F);  // the boiler's own value counts until a setting changes
    task.change_settings();
    (void)task.pass();
    CHECK(settings.dhw_setpoint_c == 48.0F);
}

TEST_CASE("boiler side: a highest flow setpoint beyond a signed byte means none, as in the original") {
    Task task(test::as_the_original());
    task.orders.heating.ch_max_c = 200.0F;
    (void)task.pass();
    CHECK(task.side.link().settings.max_ch_setpoint_c == 0);
}

TEST_CASE("boiler side: limits of the boiler reach the control") {
    Task task;
    (void)task.answer(MessageType::ReadAck, link::data_id::kChBounds, 0x4614);  // 70 and 20
    CHECK(task.side.controller().limits().cap() == 70);
    (void)task.answer(MessageType::ReadAck, link::data_id::kMaxChSetpoint, 0x3C00);
    CHECK(task.side.controller().limits().cap() == 60);
    (void)task.answer(MessageType::ReadAck, link::data_id::kMaxChSetpoint, 0x0500);  // impossible
    CHECK(task.side.controller().limits().cap() == 60);
}

TEST_CASE("boiler side: a lost boiler ends the heating") {
    Task task;
    (void)task.pass();
    CHECK(task.side.granted_requests(task.now_ms, task.hybrid).heating);
    CHECK_FALSE(task.side.granted_requests(task.now_ms + kMinuteMs + 1, task.hybrid).heating);  // also before the pass
    (void)task.pass(kMinuteMs + 1);
    CHECK_FALSE(task.side.granted_requests(task.now_ms, task.hybrid).heating);
    CHECK(task.side.controller().flow_setpoint() == kIdleFlowC);
}

TEST_CASE("boiler side: cooling only with a boiler that can") {
    Task task;
    task.orders.mode = {.ch_enable = false, .cooling = true};
    task.orders.room.raw_c = 25.0F;
    (void)task.pass();
    CHECK_FALSE(task.side.controller().cooling().called());
    (void)task.answer(MessageType::ReadAck, link::data_id::kBoilerConfiguration, 0x0400);
    (void)task.pass();
    CHECK(task.side.granted_requests(task.now_ms, task.hybrid).cooling);
    CHECK(link::high_byte(task.next_word(link::data_id::kCoolingLevel).data) == 100);
}

TEST_CASE("boiler side: a frost call of Hybrid ends the cooling in the same pass") {
    Task task;
    task.orders.heating.algorithm = Algorithm::Hybrid;
    task.orders.mode = {.ch_enable = false, .cooling = true};
    task.orders.room.raw_c = 25.0F;
    (void)task.answer(MessageType::ReadAck, link::data_id::kBoilerConfiguration, 0x0400);
    (void)task.pass();
    CHECK(task.side.controller().cooling().called());
    task.hybrid.flow_c = 35.0F;
    (void)task.pass();
    CHECK_FALSE(task.side.controller().cooling().called());
}

TEST_CASE("boiler side: a calibration that runs is known to the health check") {
    for (const bool calibrating : {false, true}) {
        Task task;
        task.orders.boiler.max_modulation_percent = 20;
        task.hybrid.calibration = calibrating;
        for (int i = 0; i < 2; ++i) {
            (void)task.answer(MessageType::ReadAck, link::data_id::kStatus, 0x000A);  // heats with a flame
        }
        (void)task.answer(MessageType::ReadAck, link::data_id::kModulation, 0x5000);  // 80 %
        (void)task.pass();
        CHECK(task.side.link().health.counters().modulation_ignored_count == (calibrating ? 0 : 1));
    }
}

TEST_CASE("boiler side: outside temperature of the boiler") {
    Task task;
    CHECK_FALSE(task.side.outside().valid);
    CHECK(task.side.outside().usable);
    CHECK_FALSE(task.side.outside().has_sensor);
    CHECK(task.answer(MessageType::ReadAck, link::data_id::kOutsideTemperature, 0x0380).store_outside_was_not_zero);
    CHECK(task.side.outside().valid);
    CHECK(task.side.outside().value_c == 3.5F);
    CHECK(task.side.outside().has_sensor);
    (void)task.answer(MessageType::DataInvalid, link::data_id::kOutsideTemperature, 0);
    CHECK_FALSE(task.side.outside().valid);
    for (int i = 0; i < 3; ++i) {
        (void)task.answer(MessageType::UnknownDataId, link::data_id::kOutsideTemperature, 0);
    }
    CHECK_FALSE(Task({}, {.unsupported = 0b10}).side.outside().usable);
    CHECK_FALSE(Task(test::as_the_original(), {.quarantined = 0b10}).side.outside().usable);
    CHECK(Task({}, {.quarantined = 0b10}).side.outside().usable);  // B10: this block was a mistake of the original
    CHECK(Task({}, {.outside_was_not_zero = true}).side.outside().has_sensor);
}

TEST_CASE("boiler side: the weekly legionella run is a boost of one hour") {
    Task task;
    task.orders.hot_water = {.setpoint_c = 50.0F, .legionella_boost = true, .legionella_weekday = 2};
    (void)task.answer(MessageType::ReadAck, link::data_id::kBoilerConfiguration, 0x0900);  // hot water, tank
    (void)task.answer(MessageType::ReadAck, link::data_id::kRemoteParameters, 0x0303);
    CHECK(task.pass().legionella == LegionellaRun::Check::Nothing);
    task.time = kLegionellaTime;
    CHECK(task.pass(500).legionella == LegionellaRun::Check::Nothing);  // looked at once a minute
    (void)task.answer(MessageType::ReadAck, link::data_id::kStatus, 0);
    CHECK(task.pass(kMinuteMs).legionella == LegionellaRun::Check::Due);
    const std::uint32_t due_ms = task.now_ms;
    CHECK(task.side.link().dhw_boost.is_active(due_ms + (60 * kMinuteMs) - 1));
    CHECK_FALSE(task.side.link().dhw_boost.is_active(due_ms + (60 * kMinuteMs)));
    CHECK(link::high_byte(task.next_word(link::data_id::kDhwSetpoint).data) == 60);
}

TEST_CASE("boiler side: no legionella run without a tank") {
    Task task;
    task.orders.hot_water = {.legionella_boost = true, .legionella_weekday = 2};
    task.time = kLegionellaTime;
    (void)task.answer(MessageType::ReadAck, link::data_id::kBoilerConfiguration, 0x0100);  // hot water, no tank
    CHECK(task.pass().legionella == LegionellaRun::Check::Nothing);
    CHECK_FALSE(task.side.link().dhw_boost.is_active(task.now_ms));
}

TEST_CASE("boiler side: hands out once that the boiler refuses the legionella run") {
    Task task;
    task.orders.hot_water = {.legionella_boost = true, .legionella_weekday = 2};
    task.time = kLegionellaTime;
    (void)task.answer(MessageType::ReadAck, link::data_id::kBoilerConfiguration, 0x0900);
    (void)task.answer(MessageType::ReadAck, link::data_id::kDhwBounds, 0x371E);  // at most 55
    CHECK(task.pass().legionella == LegionellaRun::Check::RefusedByBoiler);
    CHECK(task.pass(kMinuteMs).legionella == LegionellaRun::Check::Nothing);
    CHECK_FALSE(task.side.link().dhw_boost.is_active(task.now_ms));
}

TEST_CASE("boiler side: a highest hot-water setpoint of 128 or more is none, and to the original too low for the run") {
    for (const int upper_c : {128, 200, 234, 255}) {
        CAPTURE(upper_c);
        for (const bool repaired : {false, true}) {
            Task task(repaired ? Deviations{} : test::as_the_original());
            task.orders.hot_water = {.legionella_boost = true, .legionella_weekday = 2};
            task.time = kLegionellaTime;
            (void)task.answer(MessageType::ReadAck, link::data_id::kBoilerConfiguration, 0x0900);
            (void)task.answer(MessageType::ReadAck, link::data_id::kRemoteParameters, 0x0303);
            (void)task.answer(MessageType::ReadAck, link::data_id::kDhwBounds,
                              static_cast<std::uint16_t>((upper_c << 8) | 30));
            const LegionellaRun::Check expected =
                repaired ? LegionellaRun::Check::Due : LegionellaRun::Check::RefusedByBoiler;
            CHECK(task.pass().legionella == expected);
            CHECK(task.side.link().dhw_boost.is_active(task.now_ms) == repaired);
        }
    }
}

TEST_CASE("B147: the legionella run waits for a boiler that is lost") {
    Task task;
    task.orders.hot_water = {.legionella_boost = true, .legionella_weekday = 2};
    (void)task.answer(MessageType::ReadAck, link::data_id::kBoilerConfiguration, 0x0900);
    (void)task.pass(kMinuteMs + 1);
    task.time = kLegionellaTime;
    CHECK(task.pass(kMinuteMs).legionella == LegionellaRun::Check::Nothing);
    CHECK_FALSE(task.side.link().dhw_boost.is_active(task.now_ms));
    (void)task.answer(MessageType::ReadAck, link::data_id::kStatus, 0);
    CHECK(task.pass(kMinuteMs).legionella == LegionellaRun::Check::Due);
}

TEST_CASE("B146: the ends of the dial for hot water come from the boiler") {
    Task task;
    CHECK(task.side.hot_water_choice().upper_c == 80);
    (void)task.answer(MessageType::ReadAck, link::data_id::kDhwBounds, 0x3728);
    CHECK(task.side.hot_water_choice().upper_c == 55);
    CHECK(task.side.hot_water_choice().lower_c == 40);
}

TEST_CASE("boiler side: a boost on demand") {
    Task task;
    task.side.start_boost(task.now_ms, 10, 65.0F);
    CHECK(task.side.link().dhw_boost.is_active(task.now_ms + (10 * kMinuteMs) - 1));
    CHECK_FALSE(task.side.link().dhw_boost.is_active(task.now_ms + (10 * kMinuteMs)));
    CHECK(link::high_byte(task.next_word(link::data_id::kDhwSetpoint).data) == 65);
    (void)task.pass(10 * kMinuteMs);
    constexpr std::uint32_t kHalfOfCounterMs = 0x8000'0000;
    CHECK_FALSE(task.side.link().dhw_boost.is_active(task.now_ms + kHalfOfCounterMs + kMinuteMs));  // B07
}

TEST_CASE("boiler side: what was learned about the boiler is kept") {
    Task task;
    (void)task.answer(MessageType::ReadAck, link::data_id::kOutsideTemperature, 0x0380);
    CHECK(task.side.hourly_capability_record({}).outside_was_not_zero);
}

}  // namespace
}  // namespace ot3
