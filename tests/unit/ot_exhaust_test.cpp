// F02: the two number formats of the exhaust temperature (docs/features/F02-exhaust-temperature-format.md, "As
// agreed").
#include "ot3/ot_exhaust.h"

#include <doctest/doctest.h>

#include <cstdint>
#include <initializer_list>
#include <optional>

#include "../ot_boiler_word.h"
#include "ot3/ot_data_id.h"
#include "ot3/ot_link.h"

namespace ot3::link {
namespace {

using Told = std::optional<std::int16_t>;
constexpr Told kNoValue = std::nullopt;

constexpr std::uint32_t kSecondMs = 1000;
constexpr std::uint32_t kMinuteMs = 60 * kSecondMs;
constexpr std::uint32_t kDayMs = 24 * 60 * kMinuteMs;

struct Boiler {
    explicit Boiler(bool is_on = true, std::uint32_t start_ms = 0) : now_ms(start_ms), link(make_link(start_ms)) {
        switch_to(is_on);
    }
    void switch_to(bool is_on) { apply_settings(link, {.finds_exhaust_format = is_on}); }

    void answer(std::uint8_t id, std::uint16_t data, MessageType type = MessageType::ReadAck) {
        (void)handle_answer(link, now_ms,
                            {.word = test::boiler_word(type, id, data), .status = answer_status::kSuccess});
    }
    /// The bit counts after two equal answers.
    void flame(bool is_burning) {
        constexpr std::uint16_t kFlame = 0b1000;
        answer(data_id::kStatus, is_burning ? kFlame : 0);
        answer(data_id::kStatus, is_burning ? kFlame : 0);
    }
    void wait(std::uint32_t for_ms) {
        for (std::uint32_t passed_ms = 0; passed_ms < for_ms; passed_ms += kSecondMs) {
            now_ms += kSecondMs;
            answer(data_id::kModulation, 0);  // it is there
            if (link.boiler.flame) {
                flame(true);
            }
        }
    }
    void be_silent(std::uint32_t for_ms) {
        for (std::uint32_t passed_ms = 0; passed_ms < for_ms; passed_ms += kSecondMs) {
            now_ms += kSecondMs;
            link.presence.update(now_ms);
        }
    }
    [[nodiscard]] Told told() const { return told_exhaust_c(link.boiler, link.presence.is_lost(now_ms)); }
    /// What is told after this answer.
    Told exhaust(int number) {
        answer(data_id::kExhaustTemperature, static_cast<std::uint16_t>(number));
        return told();
    }

    std::uint32_t now_ms;
    OpenThermLink link;
};

TEST_CASE("F02: the other format from cold to hot, also after a restart while cold or hot") {
    Boiler cold;
    CHECK(cold.exhaust(0x0A00) == kNoValue);
    CHECK(cold.exhaust(0x0C80) == 13);  // 12.5
    CHECK(cold.exhaust(0x2699) == 39);  // 38.6, as three boilers of the maker send it
    CHECK(cold.exhaust(0x3700) == 55);
    CHECK(cold.exhaust(0x0100) == 1);  // could be 256 in the standard format
    Boiler hot;
    CHECK(hot.exhaust(0x3700) == kNoValue);
    CHECK(hot.exhaust(0x36C0) == 55);  // 54.75
}

TEST_CASE("F02: a boiler that keeps to the standard and never exceeds 500, over several burns") {
    Boiler boiler;
    CHECK(boiler.exhaust(35) == kNoValue);
    CHECK(boiler.exhaust(36) == kNoValue);  // without a flame it could be 0.1 in the other format
    boiler.flame(true);
    boiler.wait(210 * kSecondMs);
    CHECK(boiler.exhaust(120) == kNoValue);
    boiler.flame(false);
    boiler.wait(10 * kMinuteMs);
    CHECK(boiler.exhaust(60) == kNoValue);
    boiler.flame(true);
    boiler.wait(210 * kSecondMs);
    CHECK(boiler.exhaust(118) == 118);
    boiler.flame(false);
    CHECK(boiler.exhaust(18) == 18);
    CHECK(boiler.exhaust(-10) == -10);
    CHECK(boiler.exhaust(500) == 500);
    CHECK(boiler.exhaust(-40) == -40);
}

TEST_CASE("F02: burns of 90 s decide nothing, and a break starts the time again") {
    Boiler boiler;
    for (int burn = 0; burn < 5; ++burn) {
        boiler.flame(true);
        boiler.wait(90 * kSecondMs);
        CHECK(boiler.exhaust(90) == kNoValue);
        boiler.flame(false);
        CHECK(boiler.exhaust(90) == kNoValue);
    }
}

TEST_CASE("F02: two minutes of flame, not one second less") {
    for (const bool is_long_enough : {false, true}) {
        Boiler boiler;
        boiler.flame(true);
        boiler.wait(119 * kSecondMs);
        boiler.now_ms += is_long_enough ? 1000 : 999;
        CHECK(boiler.exhaust(90) == kNoValue);
        CHECK(boiler.exhaust(90) == (is_long_enough ? Told(90) : kNoValue));
    }
}

TEST_CASE("F02: the other format at 1 degree, with a flame of 1 min 59 s, then warmer") {
    Boiler boiler;
    boiler.flame(true);
    boiler.wait(119 * kSecondMs);
    CHECK(boiler.exhaust(0x0100) == kNoValue);
    CHECK(boiler.exhaust(0x0110) == kNoValue);
    CHECK(boiler.exhaust(0x1400) == kNoValue);
    CHECK(boiler.exhaust(0x2000) == 32);
}

TEST_CASE("F02: -10 to 2 degrees in both formats") {
    Boiler other;
    CHECK(other.exhaust(-10 * 256) == kNoValue);
    CHECK(other.exhaust(-9 * 256) == -9);
    CHECK(other.exhaust(-20) == 0);
    CHECK(other.exhaust(0) == 0);
    CHECK(other.exhaust(256) == 1);
    CHECK(other.exhaust(512) == 2);

    Boiler standard;
    standard.flame(true);
    standard.wait(3 * kMinuteMs);
    for (int number = -10; number <= 2; ++number) {
        CHECK(standard.exhaust(number) == kNoValue);
    }
}

TEST_CASE("F02: the ends of the ranges that prove a format") {
    const auto is_proof = [](int number, bool after_long_burn) {
        Boiler boiler;
        boiler.flame(after_long_burn);
        boiler.wait(3 * kMinuteMs);
        (void)boiler.exhaust(number);
        (void)boiler.exhaust(number);
        return boiler.link.boiler.exhaust_format;
    };
    for (const int number : {-10'240, -41, 501, 32'000}) {
        CHECK(is_proof(number, false) == ExhaustFormat::Fraction);
        CHECK(is_proof(number, true) == ExhaustFormat::Fraction);
    }
    for (const int number : {-32'768, -10'241, -40, 0, 19, 32'001, 32'767}) {
        CHECK(is_proof(number, true) == ExhaustFormat::Unknown);
    }
    for (const int number : {20, 500}) {
        CHECK(is_proof(number, false) == ExhaustFormat::Unknown);
        CHECK(is_proof(number, true) == ExhaustFormat::Standard);
    }
}

TEST_CASE("F02: the last numbers that are told in each format, and the next, which are no value") {
    const auto told_in_the_format_of = [](int proof, int number) {
        Boiler boiler;
        boiler.flame(true);
        boiler.wait(3 * kMinuteMs);
        (void)boiler.exhaust(proof);
        (void)boiler.exhaust(proof);
        return boiler.exhaust(number);
    };
    constexpr int kStandard = 80;
    CHECK(told_in_the_format_of(kStandard, -40) == -40);
    CHECK(told_in_the_format_of(kStandard, -41) == kNoValue);
    CHECK(told_in_the_format_of(kStandard, 500) == 500);
    CHECK(told_in_the_format_of(kStandard, 501) == kNoValue);
    constexpr int kFraction = 0x1400;
    CHECK(told_in_the_format_of(kFraction, -10'240) == -40);
    CHECK(told_in_the_format_of(kFraction, -10'241) == kNoValue);
    CHECK(told_in_the_format_of(kFraction, 0x7FFE) == 128);  // 127.99
    CHECK(told_in_the_format_of(kFraction, 0x7FFF) == kNoValue);
}

TEST_CASE("F02: one odd value decides nothing, and the two must not have the opposite between them") {
    Boiler boiler;
    boiler.flame(true);
    boiler.wait(3 * kMinuteMs);
    CHECK(boiler.exhaust(14'080) == kNoValue);
    CHECK(boiler.exhaust(80) == kNoValue);
    CHECK(boiler.exhaust(14'080) == kNoValue);
    CHECK(boiler.exhaust(80) == kNoValue);
    CHECK(boiler.exhaust(10) == kNoValue);  // proves nothing and is skipped
    CHECK(boiler.exhaust(81) == 81);
    CHECK(boiler.exhaust(14'080) == kNoValue);  // impossible in the standard format
    CHECK(boiler.exhaust(82) == 82);
}

TEST_CASE("F02: a wrong \"standard\" corrects itself") {
    Boiler boiler;
    boiler.flame(true);
    boiler.wait(3 * kMinuteMs);
    CHECK(boiler.exhaust(0x0100) == kNoValue);
    CHECK(boiler.exhaust(0x0100) == 256);
    CHECK(boiler.exhaust(0x1400) == kNoValue);
    CHECK(boiler.exhaust(0x1500) == 21);
}

TEST_CASE("F02: a flame bit that is always on, with a cold flue") {
    Boiler other;
    other.flame(true);
    other.wait(10 * kMinuteMs);
    CHECK(other.exhaust(15 * 256) == kNoValue);
    CHECK(other.exhaust(15 * 256) == 15);
    Boiler standard;
    standard.flame(true);
    standard.wait(10 * kMinuteMs);
    CHECK(standard.exhaust(15) == kNoValue);
    CHECK(standard.exhaust(15) == kNoValue);
}

TEST_CASE("F02: the marks for \"no sensor\" prove nothing and are no value") {
    Boiler boiler;
    for (const int mark : {0x8000, 0x8000, 0x7FFF, 0x7FFF}) {
        CHECK(boiler.exhaust(mark) == kNoValue);
    }
    CHECK(boiler.exhaust(0x1400) == kNoValue);
    CHECK(boiler.exhaust(0x1400) == 20);
    CHECK(boiler.exhaust(0x8000) == kNoValue);
    CHECK(boiler.exhaust(0x7FFF) == kNoValue);
    CHECK(boiler.exhaust(0x7E00) == 126);  // hotter than any proof, but a temperature
    CHECK(boiler.exhaust(0x1400) == 20);
}

TEST_CASE("F02: DATA-INVALID and a lost link are no value; the decision stays") {
    Boiler boiler;
    CHECK(boiler.exhaust(0x1400) == kNoValue);
    boiler.answer(data_id::kExhaustTemperature, 0, MessageType::DataInvalid);
    CHECK(boiler.exhaust(0x1400) == 20);
    boiler.answer(data_id::kExhaustTemperature, 0, MessageType::DataInvalid);
    CHECK(boiler.told() == kNoValue);
    CHECK(boiler.exhaust(0x0100) == 1);
    boiler.be_silent(61 * kSecondMs);
    CHECK(boiler.told() == kNoValue);
    CHECK(boiler.exhaust(0x0100) == 1);
}

TEST_CASE("F02: UNKNOWN-DATAID leaves the last value, as for the other temperatures") {
    Boiler boiler;
    (void)boiler.exhaust(0x1400);
    CHECK(boiler.exhaust(0x1400) == 20);
    boiler.answer(data_id::kExhaustTemperature, 0, MessageType::UnknownDataId);
    CHECK(boiler.told() == 20);
}

TEST_CASE("F02: when the link was lost during a burn, the time of the flame starts again") {
    Boiler boiler;
    boiler.flame(true);
    boiler.wait(3 * kMinuteMs);
    CHECK(boiler.exhaust(80) == kNoValue);
    boiler.be_silent(61 * kSecondMs);
    CHECK(boiler.exhaust(80) == kNoValue);  // the first answer after it
    boiler.flame(true);
    CHECK(boiler.exhaust(80) == kNoValue);
    boiler.wait(119 * kSecondMs);
    CHECK(boiler.exhaust(80) == kNoValue);
    boiler.wait(kSecondMs);
    CHECK(boiler.exhaust(80) == 80);
}

TEST_CASE("F02: the time of the flame across the wrap of the counter, and a flame of more than 49.7 days") {
    Boiler boiler(true, 0U - kMinuteMs);
    boiler.flame(true);
    boiler.wait(119 * kSecondMs);
    CHECK(boiler.exhaust(80) == kNoValue);
    CHECK(boiler.exhaust(80) == kNoValue);
    boiler.wait(kSecondMs);
    CHECK(boiler.exhaust(80) == kNoValue);
    for (int day = 0; day < 50; ++day) {
        boiler.now_ms += kDayMs;
        boiler.link.presence.on_answer(boiler.now_ms);
        boiler.flame(true);
    }
    boiler.now_ms = 0U - kMinuteMs + kSecondMs;  // one second after ignition by the counter
    boiler.link.presence.on_answer(boiler.now_ms);
    CHECK(boiler.exhaust(80) == 80);
}

TEST_CASE("F02: an answer counts once, however often it is read") {
    Boiler boiler;
    CHECK(boiler.exhaust(0x1400) == kNoValue);
    for (int pass = 0; pass < 5; ++pass) {
        boiler.wait(kSecondMs);
        (void)begin_pass(boiler.link, boiler.now_ms, {.own_setpoint_c = 21.0F, .room_known = true});
        CHECK(boiler.told() == kNoValue);
    }
    CHECK(boiler.exhaust(0x1400) == 20);
}

TEST_CASE("F02: moving the switch forgets the format, storing the settings again does not") {
    Boiler boiler;
    (void)boiler.exhaust(0x1400);
    boiler.switch_to(true);
    CHECK(boiler.exhaust(0x1400) == 20);
    boiler.switch_to(true);
    CHECK(boiler.told() == 20);
    boiler.switch_to(false);
    CHECK(boiler.told() == 0x1400);
    boiler.switch_to(true);
    CHECK(boiler.told() == kNoValue);
    CHECK(boiler.exhaust(0x1400) == kNoValue);
    CHECK(boiler.exhaust(0x1400) == 20);
}

TEST_CASE("F02 off: after two numbers in a row that only the other format can have the page tells of the switch") {
    Boiler boiler(false);
    const auto is_told = [&boiler](int number) {
        (void)boiler.exhaust(number);
        return boiler.link.boiler.exhaust_needs_switch;
    };
    CHECK_FALSE(is_told(14'080));
    CHECK(is_told(14'080));
    CHECK(is_told(501));
    CHECK(is_told(32'000));
    for (const int other : {500, 60, 0, -41, -10'240, -32'768, 32'001, 32'767}) {
        CAPTURE(other);
        CHECK_FALSE(is_told(other));
        CHECK_FALSE(is_told(other));
        CHECK_FALSE(is_told(14'080));
        CHECK(is_told(14'080));
    }
    boiler.answer(data_id::kExhaustTemperature, 0, MessageType::DataInvalid);
    CHECK_FALSE(boiler.link.boiler.exhaust_needs_switch);

    CHECK(is_told(14'080));
    boiler.switch_to(true);
    CHECK_FALSE(boiler.link.boiler.exhaust_needs_switch);
    CHECK_FALSE(is_told(14'080));
    CHECK_FALSE(is_told(14'080));
    boiler.switch_to(false);
    CHECK_FALSE(is_told(14'080));
    CHECK(is_told(14'080));
}

TEST_CASE("F02 off: every number of the boiler is told as in the original, and none that it has not sent") {
    Boiler boiler(false);
    CHECK(boiler.told() == kNoValue);  // before the first answer
    boiler.flame(true);
    boiler.wait(3 * kMinuteMs);
    int different = 0;
    for (int number = -32'768; number <= 32'767; ++number) {
        different += boiler.exhaust(number) == number ? 0 : 1;
    }
    CHECK(different == 0);
    (void)boiler.exhaust(14'080);
    boiler.answer(data_id::kExhaustTemperature, 0, MessageType::DataInvalid);
    CHECK(boiler.told() == kNoValue);
    CHECK(boiler.exhaust(14'080) == 14'080);
    boiler.be_silent(61 * kSecondMs);
    CHECK(boiler.link.presence.is_lost(boiler.now_ms));
    CHECK(boiler.told() == 14'080);
}

}  // namespace
}  // namespace ot3::link
