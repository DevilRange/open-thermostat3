// When a word may be sent, when it is repeated, and when the boiler counts as lost.
#include "ot3/ot_adapter.h"

#include <doctest/doctest.h>

#include <array>
#include <limits>

#include "../ot_boiler_word.h"
#include "ot3/ot_dhw_boost.h"
#include "ot3/ot_errors.h"
#include "ot3/ot_presence.h"
#include "ot3/stm_messages.h"

namespace ot3::link {
namespace {

constexpr std::uint32_t kCounterMax = std::numeric_limits<std::uint32_t>::max();

TEST_CASE("adapter: waits up to 2 s for the STM32") {
    LinkAdapter adapter(true);
    CHECK(adapter.is_idle());
    CHECK_FALSE(adapter.tick(0));
    adapter.on_word_sent(1000);
    CHECK(adapter.is_waiting());
    CHECK_FALSE(adapter.tick(3000));
    CHECK(adapter.is_waiting());
    CHECK(adapter.tick(3001));
    CHECK(adapter.is_idle());
}

TEST_CASE("adapter: rests for 100 ms after an answer") {
    LinkAdapter adapter(true);
    adapter.on_word_sent(1000);
    adapter.on_answer(1100);
    CHECK_FALSE(adapter.is_waiting());
    CHECK_FALSE(adapter.tick(1200));
    CHECK_FALSE(adapter.is_idle());
    CHECK_FALSE(adapter.tick(1201));
    CHECK(adapter.is_idle());
}

TEST_CASE("D1: the adapter goes on after the counter wrap") {
    LinkAdapter ours(true);
    LinkAdapter original(false);
    for (LinkAdapter* const adapter : {&ours, &original}) {
        adapter->on_answer(kCounterMax - 200);
        CHECK_FALSE(adapter->tick(500));
    }
    CHECK(ours.is_idle());
    CHECK_FALSE(original.is_idle());
}

TEST_CASE("presence: a boiler is lost after 60 s without an answer") {
    BoilerPresence presence(1000, true);
    CHECK_FALSE(presence.has_answered());
    CHECK(presence.last_answer_ms() == 1000);
    CHECK(presence.connection(1000, false) == Connection::None);
    CHECK_FALSE(presence.is_lost(61'000));
    CHECK(presence.is_lost(61'001));
    presence.on_answer(70'000);
    CHECK(presence.has_answered());
    CHECK_FALSE(presence.is_lost(70'000));
    CHECK(presence.connection(71'149, false) == Connection::Ok);
    CHECK(presence.connection(71'149, true) == Connection::Fault);
    CHECK(presence.connection(71'150, false) == Connection::None);
}

TEST_CASE("the connection as `otStatus` tells it (spec 03c, 4.3)") {
    CHECK(text_of(Connection::Ok) == "OK");
    CHECK(text_of(Connection::Fault) == "Fault");
    CHECK(text_of(Connection::None) == "No connection");
}

TEST_CASE("presence: a loss lasts until the boiler answers, however long that takes") {
    BoilerPresence ours(0, true);
    BoilerPresence original(0, false);
    for (BoilerPresence* const presence : {&ours, &original}) {
        presence->on_answer(0);
        presence->update(60'000);
        CHECK_FALSE(presence->is_lost(60'000));
        presence->update(60'001);
        CHECK(presence->is_lost(kCounterMax));
    }
    CHECK(ours.is_lost(5));  // the counter has wrapped
    CHECK(ours.connection(5, false) == Connection::None);
    CHECK_FALSE(original.is_lost(5));
    CHECK(original.connection(5, false) == Connection::Ok);
    ours.on_answer(6);
    CHECK_FALSE(ours.is_lost(6));
    CHECK(ours.connection(6, false) == Connection::Ok);
}

TEST_CASE("presence: an answer stamped just after the pass is new") {
    BoilerPresence ours(0, true);
    BoilerPresence original(0, false);
    for (BoilerPresence* const presence : {&ours, &original}) {
        presence->on_answer(5001);
        presence->update(5000);
        CHECK(presence->is_lost(5000) == (presence == &original));
        CHECK_FALSE(presence->is_lost(5001));
    }
    CHECK(ours.connection(5000, false) == Connection::Ok);
}

TEST_CASE("presence: only a stamp at most 60 s ahead is new, a boiler that nobody has asked about for weeks is lost") {
    constexpr std::uint32_t kDayMs = 86'400'000;
    for (const std::uint32_t pass_ms : {5000U, kCounterMax - 10, kCounterMax}) {
        CAPTURE(pass_ms);
        BoilerPresence presence(pass_ms, true);
        presence.on_answer(pass_ms + 60'000);
        CHECK_FALSE(presence.is_lost(pass_ms));
        presence.on_answer(pass_ms + 60'001);
        CHECK(presence.is_lost(pass_ms));
        for (const std::uint32_t days : {25U, 40U, 49U}) {
            CAPTURE(days);
            presence.on_answer(pass_ms - (days * kDayMs));
            CHECK(presence.is_lost(pass_ms));
        }
    }
}

TEST_CASE("presence: a lost boiler stays lost in the last minute before the counter comes round") {
    BoilerPresence presence(0, true);
    presence.on_answer(100'000);
    presence.update(160'001);
    CHECK(presence.is_lost(160'001));
    presence.update(70'000);  // 49.7 days less 30 s after the answer
    CHECK(presence.is_lost(70'000));
    CHECK(presence.connection(70'000, false) == Connection::None);
}

TEST_CASE("boost: active until its end") {
    DhwBoost boost(true);
    CHECK_FALSE(boost.is_active(0));
    CHECK(boost.temperature_c() == 60.0F);
    boost.start(1000, 60, 55.0F);
    CHECK(boost.end_ms() == 3'601'000);
    CHECK(boost.temperature_c() == 55.0F);
    boost.update(3'600'999);
    CHECK(boost.is_active(3'600'999));
    CHECK_FALSE(boost.is_active(3'601'000));
}

TEST_CASE("boost: an end at 0 is moved by one, because 0 means none") {
    DhwBoost boost(true);
    boost.start(kCounterMax - 59'999, 1, 60.0F);
    CHECK(boost.end_ms() == 1);
    CHECK(boost.is_active(0));
    CHECK_FALSE(boost.is_active(1));
}

TEST_CASE("S3: a boost that has ended does not come back") {
    constexpr std::uint32_t kEndMs = 60'000;
    constexpr std::uint32_t kLastMomentMs = kEndMs + (1U << 31U);
    constexpr std::uint32_t kLaterMs = kLastMomentMs + 1;
    DhwBoost ours(true);
    DhwBoost original(false);
    for (DhwBoost* const boost : {&ours, &original}) {
        boost->start(0, 1, 60.0F);
        boost->update(kEndMs);
        CHECK_FALSE(boost->is_active(kEndMs));
    }
    CHECK_FALSE(ours.is_active(kLaterMs));
    CHECK_FALSE(original.is_active(kLastMomentMs));
    CHECK(original.is_active(kLaterMs));
}

TEST_CASE("the status byte of an answer decides whether the word is repeated") {
    struct Row {
        std::uint32_t word;
        std::uint8_t status;
        ExchangeError error;
        RepeatDecision repeat;
    };
    const std::uint32_t good = test::boiler_word(MessageType::ReadAck, 25, 0);
    const std::uint32_t invalid = test::boiler_word(MessageType::DataInvalid, 25, 0);
    const std::uint32_t unknown = test::boiler_word(MessageType::UnknownDataId, 25, 0);
    const std::array<Row, 8> rows = {{
        {good, answer_status::kSuccess, ExchangeError::None, RepeatDecision::Stop},
        {good, answer_status::kNotInitialised, ExchangeError::NotInitialised, RepeatDecision::Keep},
        {0, answer_status::kTimeout, ExchangeError::Timeout, RepeatDecision::Start},
        {good ^ 1U, answer_status::kInvalid, ExchangeError::Parity, RepeatDecision::Start},
        {good, answer_status::kInvalid, ExchangeError::OtherInvalid, RepeatDecision::Start},
        {invalid, answer_status::kInvalid, ExchangeError::OtherInvalid, RepeatDecision::Stop},
        {unknown, answer_status::kInvalid, ExchangeError::None, RepeatDecision::Stop},
        {good, 77, ExchangeError::None, RepeatDecision::Stop},
    }};
    for (const Row& row : rows) {
        const AnswerVerdict verdict = judge_answer(row.word, row.status);
        CHECK(verdict.error == row.error);
        CHECK(verdict.repeat == row.repeat);
    }
}

TEST_CASE("errors are counted by kind") {
    ExchangeStatistics statistics;
    count_error(statistics, ExchangeError::None);
    count_error(statistics, ExchangeError::NotInitialised);
    count_error(statistics, ExchangeError::Parity);
    count_error(statistics, ExchangeError::Parity);
    count_error(statistics, ExchangeError::OtherInvalid);
    count_error(statistics, ExchangeError::Timeout);
    CHECK(statistics.not_initialised == 1);
    CHECK(statistics.parity_errors == 2);
    CHECK(statistics.other_invalid == 1);
    CHECK(statistics.timeouts == 1);
    CHECK(statistics.sent == 0);
}

TEST_CASE("statistics as text") {
    CHECK(StatisticsText({}).text() == "0% / 0% / 0% / 0%");
    CHECK(StatisticsText({.sent = 200, .not_initialised = 200, .parity_errors = 1, .other_invalid = 2, .timeouts = 25})
              .text() == "0% / 1% / 12% / 100%");
    // More answers than words: 8 bits are left of the percentage.
    CHECK(StatisticsText(
              {.sent = 100, .not_initialised = 255, .parity_errors = 255, .other_invalid = 255, .timeouts = 256})
              .text() == "255% / 255% / 0% / 255%");
}

TEST_CASE("a failed word is repeated for 60 s after the first failure") {
    RepeatTimer timer;
    CHECK_FALSE(timer.must_repeat(1000));
    timer.apply(RepeatDecision::Keep, 1000);
    CHECK_FALSE(timer.must_repeat(1000));
    timer.apply(RepeatDecision::Start, 1000);
    timer.apply(RepeatDecision::Start, 5000);
    timer.apply(RepeatDecision::Keep, 5000);
    CHECK(timer.first_failure_ms() == 1000);
    CHECK(timer.must_repeat(61'000));
    CHECK_FALSE(timer.must_repeat(61'001));
    timer.apply(RepeatDecision::Stop, 5000);
    CHECK_FALSE(timer.must_repeat(5000));
}

}  // namespace
}  // namespace ot3::link
