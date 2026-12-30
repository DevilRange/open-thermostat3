// The parts together: passes, answers, settings, and the deviations that show in what is sent.
#include "ot3/ot_link.h"

#include <doctest/doctest.h>

#include <limits>

#include "../ot_boiler_word.h"
#include "ot3/ot_data_id.h"
#include "ot3/ot_frame.h"

namespace ot3::link {
namespace {

constexpr float kUnknown = std::numeric_limits<float>::quiet_NaN();
constexpr std::uint32_t kCounterMax = std::numeric_limits<std::uint32_t>::max();
constexpr PassInput kInput = {.own_setpoint_c = 21.0F, .room_known = true};

OpenThermAnswer good_answer(std::uint8_t data_id, std::uint16_t data = 0) {
    return {.word = test::boiler_word(MessageType::ReadAck, data_id, data), .status = answer_status::kSuccess};
}

TEST_CASE("target: the user's setpoint, moved by more than 0.1") {
    RoomTarget target;
    CHECK_FALSE(target.update(kUnknown));
    CHECK(target.target_c() == 0.0F);
    CHECK(target.update(0.1F));  // a little more than 0.1
    CHECK(target.update(21.0F));
    CHECK_FALSE(target.update(21.05F));
    CHECK(target.target_c() == 21.05F);
    CHECK_FALSE(target.update(kUnknown));
    CHECK(target.target_c() == 21.05F);
}

TEST_CASE("target: a remote setpoint counts after three equal values") {
    RoomTarget target;
    (void)target.update(21.0F);
    target.on_remote_setpoint(18.0F);
    target.on_remote_setpoint(18.0F);
    CHECK_FALSE(target.update(21.0F));
    target.on_remote_setpoint(18.0F);
    CHECK(target.update(21.0F));
    CHECK(target.target_c() == 18.0F);
    target.on_remote_setpoint(18.0F);
    CHECK(target.remote().count == 3);
    for (const float none : {0.0F, -1.0F, 30.5F}) {
        target.on_remote_setpoint(none);
    }
    CHECK(target.update(21.0F));
    CHECK(target.target_c() == 21.0F);
}

TEST_CASE("target: the user overrules a remote setpoint only if the boiler allows it") {
    RoomTarget target;
    (void)target.update(21.0F);
    for (int i = 0; i < 3; ++i) {
        target.on_remote_setpoint(18.0F);
    }
    (void)target.update(20.0F);
    CHECK(target.target_c() == 18.0F);
    target.on_override_function(0b01);
    (void)target.update(20.0F);
    CHECK(target.target_c() == 18.0F);
    (void)target.update(19.0F);
    CHECK(target.target_c() == 19.0F);
    target.on_remote_setpoint(18.0F);
    CHECK_FALSE(target.update(19.0F));
    for (int i = 0; i < 3; ++i) {
        target.on_remote_setpoint(17.0F);
    }
    CHECK(target.update(19.0F));
    CHECK(target.target_c() == 17.0F);
}

TEST_CASE("target: a change by the user is compared in single precision, a move of the target in double") {
    // 0.1F is a little more than 0.1. Only numbers near 0 can be apart by exactly that much.
    RoomTarget target;
    (void)target.update(0.0F);
    target.on_override_function(0b01);
    for (int i = 0; i < 3; ++i) {
        target.on_remote_setpoint(18.0F);
    }
    (void)target.update(0.1F);
    CHECK(target.target_c() == 18.0F);
    (void)target.update(0.3F);
    CHECK(target.target_c() == 0.3F);
}

TEST_CASE("the control pass runs once per second and when the target moves") {
    OpenThermLink link = make_link(0);
    CHECK(begin_pass(link, 0, kInput) == ControlWork::Full);
    CHECK(begin_pass(link, 999, kInput) == ControlWork::None);
    CHECK(begin_pass(link, 1000, kInput) == ControlWork::Full);
    CHECK(begin_pass(link, 1100, {.own_setpoint_c = 22.0F, .room_known = true}) == ControlWork::Full);
    CHECK(begin_pass(link, 2099, {.own_setpoint_c = 22.0F, .room_known = true}) == ControlWork::None);
}

TEST_CASE("during a calibration the health check does not judge the modulation limit") {
    OpenThermLink link = make_link(0);
    set_max_modulation(link, 50, false);
    link.boiler.flame = true;
    link.boiler.ch_active = true;
    link.boiler.modulation_percent = 80;
    for (std::uint32_t now_ms = 0; now_ms < 6000; now_ms += 1000) {
        const PassInput calibrating = {.own_setpoint_c = 21.0F, .room_known = true, .calibrating = true};
        CHECK(begin_pass(link, now_ms, calibrating) == ControlWork::Full);
    }
    CHECK(link.health.counters().modulation_ignored_count == 0);
    CHECK_FALSE(link.health.counters().modulation_limit_ignored);
}

TEST_CASE("without a room temperature only the cooling step runs") {
    OpenThermLink link = make_link(0);
    CHECK(begin_pass(link, 0, {.own_setpoint_c = 21.0F}) == ControlWork::CoolingOnly);
    CHECK(begin_pass(link, 500, {.own_setpoint_c = 22.0F}) == ControlWork::CoolingOnly);
    CHECK(link.last_control_ms == 0);
    CHECK(begin_pass(link, 1000, {.own_setpoint_c = 22.0F}) == ControlWork::CoolingOnly);
    CHECK(link.last_control_ms == 1000);
}

TEST_CASE("one word at a time, the next one after the pause") {
    OpenThermLink link = make_link(0);
    (void)begin_pass(link, 0, kInput);
    const PassResult first = exchange(link, 0, {});
    REQUIRE(first.sent.has_value());
    CHECK(first.sent->word == build_request(MessageType::ReadData, 3, 0));
    CHECK_FALSE(first.sent->from_boiler);
    CHECK(first.sleep_ms == 100);
    CHECK_FALSE(exchange(link, 100, {}).sent.has_value());

    const AnswerResult answer = handle_answer(link, 150, good_answer(3, 0x0100));
    CHECK(answer.accepted);
    CHECK(answer.received.from_boiler);
    CHECK_FALSE(answer.ch_limits_answered);
    const PassResult second = exchange(link, 200, {});
    CHECK_FALSE(second.sent.has_value());
    CHECK(second.sleep_ms == 450);
    CHECK(exchange(link, 650, {}).sent.has_value());
    CHECK(link.statistics.sent == 2);
}

TEST_CASE("a silent STM32 is reported and the word given up") {
    OpenThermLink link = make_link(0);
    CHECK(exchange(link, 0, {}).sent.has_value());
    const PassResult late = exchange(link, 2001, {});
    CHECK(late.stm32_timed_out);
    REQUIRE(late.sent.has_value());
    CHECK(parse_word(late.sent->word).data_id == 2);
}

TEST_CASE("a failed word is sent again for a minute") {
    OpenThermLink link = make_link(0);
    const std::uint32_t word = exchange(link, 0, {}).sent->word;
    (void)handle_answer(link, 1000, {.word = 0, .status = answer_status::kTimeout});
    CHECK(exchange(link, 1101, {}).sent->word == word);
    (void)handle_answer(link, 2101, {.word = 0, .status = answer_status::kTimeout});
    CHECK(exchange(link, 61'000, {}).sent->word == word);
    (void)handle_answer(link, 61'001, {.word = 0, .status = answer_status::kTimeout});
    CHECK(exchange(link, 61'102, {}).sent->word != word);
    CHECK_FALSE(link.repeat.first_failure_ms().has_value());
    CHECK(link.statistics.timeouts == 3);
}

TEST_CASE("a repeated word counts as sent") {
    OpenThermLink link = make_link(0);
    for (std::uint32_t now_ms = 0; now_ms < 4000; now_ms += 1000) {
        CHECK(exchange(link, now_ms, {}).sent.has_value());
        (void)handle_answer(link, now_ms + 500, {.word = 0, .status = answer_status::kTimeout});
    }
    CHECK(link.statistics.sent == 4);
    CHECK(link.statistics.timeouts == 4);
}

TEST_CASE("a failure before our first word: a word with everything off goes out first, then the schedule starts") {
    for (const std::uint8_t status : {answer_status::kInvalid, answer_status::kTimeout}) {
        OpenThermLink link = make_link(0);
        (void)handle_answer(link, 0, {.word = 0, .status = status});
        CHECK(exchange(link, 101, {}).sent->word == 0);
        (void)handle_answer(link, 200, good_answer(data_id::kStatus, 0));
        CHECK(exchange(link, 301, {}).sent->word == build_request(MessageType::ReadData, 3, 0));
    }
}

TEST_CASE("a damaged answer is no sign of life") {
    OpenThermLink link = make_link(0);
    const std::uint32_t damaged = good_answer(25, 0x2800).word ^ 1U;
    const AnswerResult result = handle_answer(link, 5000, {.word = damaged, .status = answer_status::kInvalid});
    CHECK_FALSE(result.accepted);
    CHECK_FALSE(link.presence.has_answered());
    CHECK(link.boiler.flow_c.value == 0.0F);
    CHECK(link.statistics.parity_errors == 1);
}

TEST_CASE("answers reach the room target and the hot-water setpoint") {
    OpenThermLink link = make_link(0);
    for (int i = 0; i < 3; ++i) {
        (void)handle_answer(link, 100, good_answer(data_id::kRemoteRoomSetpoint, 0x1200));
    }
    (void)handle_answer(link, 100, good_answer(data_id::kOverrideFunction, 0x0001));
    CHECK(link.room_target.remote().active_c == 18.0F);
    CHECK(link.room_target.remote().function == 1);
    (void)handle_answer(link, 100, good_answer(data_id::kDhwSetpoint, 0x3700));
    CHECK(link.settings.dhw_setpoint_c == 55.0F);
    const std::uint32_t written = test::boiler_word(MessageType::WriteAck, data_id::kDhwSetpoint, 0x2800);
    (void)handle_answer(link, 100, {.word = written, .status = answer_status::kSuccess});
    const std::uint32_t unknown = test::boiler_word(MessageType::UnknownDataId, data_id::kDhwSetpoint, 0x2800);
    (void)handle_answer(link, 100, {.word = unknown, .status = answer_status::kSuccess});
    CHECK(link.settings.dhw_setpoint_c == 55.0F);
    CHECK(handle_answer(link, 100, good_answer(data_id::kChBounds, 0x5014)).ch_limits_answered);
}

TEST_CASE("B11: that the boiler has an outside sensor is stored at once and survives a restart") {
    OpenThermLink link = make_link(0);
    load_capabilities(link, {});
    CHECK_FALSE(handle_answer(link, 100, good_answer(data_id::kOutsideTemperature, 0)).store_outside_was_not_zero);
    CHECK_FALSE(link.boiler.outside_was_not_zero);
    CHECK(handle_answer(link, 200, good_answer(data_id::kOutsideTemperature, 0x0300)).store_outside_was_not_zero);
    CHECK_FALSE(handle_answer(link, 300, good_answer(data_id::kOutsideTemperature, 0x0400)).store_outside_was_not_zero);

    OpenThermLink restarted = make_link(0);
    load_capabilities(restarted, {.outside_was_not_zero = true});
    (void)handle_answer(restarted, 100, good_answer(data_id::kOutsideTemperature, 0));
    CHECK(restarted.boiler.outside_was_not_zero);
    CHECK(restarted.boiler.outside_c.state == ValueState::Valid);
}

TEST_CASE("B11: the original does not learn that there is an outside sensor") {
    Deviations original;
    original.boiler_zero_is_a_value = false;
    OpenThermLink link = make_link(0, original);
    CHECK_FALSE(handle_answer(link, 100, good_answer(data_id::kOutsideTemperature, 0x0300)).store_outside_was_not_zero);
    CHECK_FALSE(link.boiler.outside_was_not_zero);
}

TEST_CASE("what is learned about a boiler is stored each hour, and forgotten when it is replaced") {
    OpenThermLink link = make_link(0);
    const CapabilityRecord stored = {
        .unsupported = 0b100, .identity = 0x0B11, .outside_was_not_zero = true, .ch_limit_c = 55};
    load_capabilities(link, stored);
    CapabilityRecord record = hourly_capability_record(link, stored);  // before ID 3 is answered
    CHECK(record.identity == 0x0B11);
    CHECK(record.unsupported == 0b100);
    CHECK(record.outside_was_not_zero);
    CHECK(record.ch_limit_c == 55);

    (void)handle_answer(link, 100, good_answer(data_id::kBoilerConfiguration, 0x010C));
    record = hourly_capability_record(link, stored);
    CHECK(record.identity == 0x0C00);
    CHECK(record.unsupported == 0);
    CHECK_FALSE(record.outside_was_not_zero);
    CHECK(record.ch_limit_c == 0);
    CHECK_FALSE(link.boiler.outside_was_not_zero);
    CHECK(handle_answer(link, 200, good_answer(data_id::kOutsideTemperature, 0x0300)).store_outside_was_not_zero);

    load_capabilities(link, stored);  // of another boiler than the one that is known now
    CHECK_FALSE(link.boiler.outside_was_not_zero);
    CHECK(link.ch_limit.limit_to_undo_c() == 0);
    CHECK_FALSE(link.capabilities.is_unsupported(data_id::kCapacity));
}

std::uint32_t word_for(OpenThermLink& link, std::uint8_t id, std::uint32_t now_ms = 0) {
    return build_word_for(link, id, now_ms, {});
}

TEST_CASE("hot-water setpoint: written if the boiler allows it, the boost first") {
    OpenThermLink link = make_link(0);
    apply_settings(link, {.dhw_setpoint_c = 50.0F});
    link.boiler.dhw_setpoint_writable = false;
    CHECK(word_for(link, 56) == build_request(MessageType::ReadData, 56, 0));
    link.boiler.dhw_setpoint_writable = true;
    CHECK(word_for(link, 56) == build_request(MessageType::WriteData, 56, 0x3200));
    link.dhw_boost.start(0, 1, 65.0F);
    CHECK(word_for(link, 56) == build_request(MessageType::WriteData, 56, 0x4100));
    CHECK(word_for(link, 56, 60'000) == build_request(MessageType::WriteData, 56, 0x3200));
}

TEST_CASE("the maximum modulation is sent three times after each change, or for ever") {
    OpenThermLink link = make_link(0);
    apply_settings(link, {.master_id = 9, .max_ch_setpoint_c = 55, .max_modulation_percent = 120});
    CHECK(link.settings.master_id == 9);
    CHECK(link.settings.max_ch_setpoint_c == 55);
    CHECK(link.settings.max_modulation_percent == 100);
    (void)word_for(link, 14);
    (void)handle_answer(link, 0, good_answer(14));
    CHECK(link.history.max_modulation_sent == 1);
    set_max_modulation(link, 100, false);
    CHECK(link.history.max_modulation_sent == 1);
    set_max_modulation(link, 40, false);
    CHECK(link.history.max_modulation_sent == 0);
    (void)word_for(link, 14);
    (void)handle_answer(link, 0, good_answer(14));
    set_max_modulation(link, 40, true);
    CHECK(link.history.max_modulation_sent == 0);
    (void)word_for(link, 14);
    (void)handle_answer(link, 0, good_answer(14));
    CHECK(link.history.max_modulation_sent == 0);
}

/// How often an ID goes out within five minutes with a boiler that answers everything.
int count_sent(OpenThermLink& link, std::uint8_t id, const ControlRequest& request) {
    int count = 0;
    for (std::uint32_t now_ms = 0; now_ms < 300'000; now_ms += 500) {
        (void)begin_pass(link, now_ms, kInput);
        const PassResult pass = exchange(link, now_ms, request);
        if (pass.sent.has_value()) {
            const Frame word = parse_word(pass.sent->word);
            count += word.data_id == id ? 1 : 0;
            const MessageType type = word.type == MessageType::WriteData ? MessageType::WriteAck : MessageType::ReadAck;
            (void)handle_answer(link, now_ms + 100,
                                {.word = test::boiler_word(type, word.data_id, 0x0303), .status = 1});
        }
    }
    return count;
}

TEST_CASE("schedule conditions: modulation three times, cooling until its level is back at 0") {
    OpenThermLink link = make_link(0);
    CHECK(count_sent(link, 14, {.wishes = {.hot_water = true}}) == 3);
    link = make_link(0);
    apply_settings(link, {.max_modulation_percent = 40, .repeat_max_modulation = true});
    CHECK(count_sent(link, 14, {.wishes = {.hot_water = true}}) > 3);
    link = make_link(0);
    CHECK(count_sent(link, 7, {.wishes = {}, .cooling_mode = true}) == 0);
    link.history.cooling_level_sent = 20;
    CHECK(count_sent(link, 7, {}) == 0);
}

TEST_CASE("cooling level goes out while cooling is in use") {
    OpenThermLink link = make_link(0);
    link.boiler.cooling_supported = true;
    link.history.cooling_level_sent = 20;
    for (int i = 0; i < 11; ++i) {
        link.schedule.advance({.cooling_in_use = true}, link.capabilities);
    }
    CHECK(exchange(link, 0, {}).sent.has_value());
    CHECK(link.schedule.next_id() != data_id::kCoolingLevel);
}

TEST_CASE("K15: no hot-water setpoint while hot water is off, except for a boost") {
    Deviations original;
    original.no_dhw_setpoint_while_off = false;
    OpenThermLink link = make_link(0);
    CHECK(count_sent(link, 56, {.wishes = {.hot_water = false}}) ==
          1);  // once after the start: no boost value may stay
    link = make_link(0);
    CHECK(count_sent(link, 56, {.wishes = {.hot_water = true}}) > 1);
    link = make_link(0);
    link.dhw_boost.start(0, 60, 60.0F);
    CHECK(count_sent(link, 56, {.wishes = {.hot_water = false}}) > 1);
    link = make_link(0, original);
    CHECK(count_sent(link, 56, {.wishes = {.hot_water = false}}) > 1);
}

TEST_CASE("D1: the link goes on sending after the counter wrap") {
    Deviations original;
    original.wrap_safe_timers = false;
    for (const bool is_ours : {true, false}) {
        OpenThermLink link = make_link(kCounterMax - 200, is_ours ? Deviations{} : original);
        CHECK(exchange(link, kCounterMax - 200, {}).sent.has_value());
        (void)handle_answer(link, kCounterMax - 150, good_answer(3));
        const auto sent = exchange(link, 500, {}).sent;
        CHECK(sent.has_value() == is_ours);
        CHECK((!sent.has_value() || sent->time_ms == 500));
    }
}

// The task that sends and the one that takes the answers read the clock for themselves. For a moment one of them can
// have the last value before the wrap and the other one the first after it.
TEST_CASE("B01: the word and its answer carry times from different sides of the counter wrap") {
    constexpr std::uint32_t kBefore = kCounterMax - 1;
    constexpr std::uint32_t kAfter = 3;
    constexpr ControlRequest kHeat = {.flow_setpoint_c = 40.0F, .wishes = {.heating = true}};
    struct Times {
        std::uint32_t sent_ms;
        std::uint32_t answered_ms;
    };
    for (const Times times : {Times{kBefore, kAfter}, Times{kAfter, kBefore}}) {
        CAPTURE(times.sent_ms);
        OpenThermLink link = make_link(kBefore - 100);
        REQUIRE(exchange(link, times.sent_ms, {}).sent.has_value());
        (void)handle_answer(link, times.answered_ms, good_answer(3));
        (void)begin_pass(link, times.sent_ms, kInput);
        CHECK(build_word_for(link, 0, times.sent_ms, kHeat) == build_request(MessageType::ReadData, 0, 0x0100));
        CHECK_FALSE(exchange(link, 50, {}).sent.has_value());  // the rest after an answer
        CHECK(exchange(link, 600, {}).sent.has_value());
    }
}

TEST_CASE("no heating is requested while the boiler is lost, even after 49.7 days") {
    OpenThermLink link = make_link(0);
    const ControlRequest heat = {.flow_setpoint_c = 40.0F, .wishes = {.heating = true}};
    CHECK(build_word_for(link, 0, 0, heat) == build_request(MessageType::ReadData, 0, 0x0100));
    (void)begin_pass(link, 60'001, kInput);
    CHECK(build_word_for(link, 0, 60'001, heat) == 0);
    CHECK(build_word_for(link, 0, 5, heat) == 0);
}

}  // namespace
}  // namespace ot3::link
