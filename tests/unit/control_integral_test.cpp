#include <doctest/doctest.h>

#include <cmath>
#include <limits>
#include <string>

#include "original_behaviour.h"
#include "ot3/integral_store.h"
#include "ot3/integral_text.h"
#include "ot3/number_text.h"

namespace {

using namespace ot3::control;
using ot3::Deviations;
using ot3::test::as_the_original;
using ot3::test::only;
using Result = IntegralStore::MessageResult;

constexpr float kNan = std::numeric_limits<float>::quiet_NaN();
constexpr std::uint32_t kSetupMs = 5000;
constexpr std::uint32_t kStartOverMs = 15'000;
constexpr std::uint32_t kNowS = 1'790'000'000;
constexpr IntegralUse kPid{.selected = Algorithm::Pid, .cap_c = 80};
constexpr IntegralUse kHybrid{.selected = Algorithm::Hybrid, .cap_c = 80};

TEST_CASE("number text: what counts as a number") {
    CHECK(parse_number("20.5") == 20.5F);
    CHECK(parse_number(" \t-3 \r\n") == -3.0F);
    CHECK(parse_number("+4.") == 4.0F);
    CHECK(parse_number("1e1") == 10.0F);
    CHECK(parse_number("0x1A") == 26.0F);
    CHECK(parse_number("-0X.8") == -0.5F);
    CHECK(parse_number("0") == 0.0F);
    CHECK(std::signbit(parse_number("-0").value_or(1.0F)));
    for (const char* text : {"", "  ", "-", "+", "abc", "20,5", "20.5x", "2 0", "nan", "-inf", "1e39", "0x", "0xg",
                             "--4", "+-4", "0x-4", "e5", "."}) {
        CAPTURE(text);
        CHECK_FALSE(parse_number(text).has_value());
    }
}

TEST_CASE("number text: whole numbers of 32 bits") {
    CHECK(parse_unsigned(" 4294967295 ") == 4294967295U);
    for (const char* text : {"", "-1", "+1", "4294967296", "1.5", "1 2", "x"}) {
        CAPTURE(text);
        CHECK_FALSE(parse_unsigned(text).has_value());
    }
}

TEST_CASE("integral message: read") {
    CHECK(parse_integral("44.5;1790000000") == 44.5F);
    CHECK(parse_unix_time("44.5;1790000000") == 1790000000U);
    CHECK(parse_integral(" 44.5") == 44.5F);
    CHECK(parse_unix_time("44.5") == 0U);
    CHECK(parse_unix_time("44.5;") == 0U);
    CHECK(parse_unix_time("44.5;soon") == 0U);
    CHECK_FALSE(parse_integral(";1790000000").has_value());
    CHECK_FALSE(parse_integral("").has_value());
}

TEST_CASE("integral message: written with four decimals, halves to even, as by printf") {
    CHECK(format_integral_message({.value = 30.0F, .unix_time_s = 0}).view() == "30.0000");
    CHECK(format_integral_message({.value = -7.25F, .unix_time_s = 4294967295U}).view() == "-7.2500;4294967295");
    CHECK(format_integral_message({.value = 1e6F, .unix_time_s = 0}).view() == "1000000.0000");
    CHECK(format_integral_message({.value = 1.1e6F, .unix_time_s = 0}).view() == "nan");
    CHECK(format_integral_message({.value = kNan, .unix_time_s = 0}).view() == "nan");
    for (float value = 0.0F; value < 82.0F; value += 0.0078125F) {  // many exact halves in the fifth decimal
        std::array<char, 32> expected{};
        (void)std::snprintf(expected.data(), expected.size(), "%.4f", static_cast<double>(value));
        CHECK(format_integral_message({.value = value, .unix_time_s = 0}).view() == expected.data());
    }
}

TEST_CASE("integral message: the time is left out while the clock is not set") {
    CHECK(integral_text(30.0F, 1'735'689'600).view() == "30.0000");
    CHECK(integral_text(30.0F, 1'735'689'601).view() == "30.0000;1735689601");
}

TEST_CASE("the value to store follows the algorithm that ran last") {
    CHECK(integral_to_store(Algorithm::Pid, 40.0F, 3.0F) == 40.0F);
    CHECK(integral_to_store(Algorithm::Curve, 40.0F, 3.0F) == 40.0F);
    CHECK(integral_to_store(Algorithm::Hybrid, 40.0F, 3.0F) == 3.0F);
}

TEST_CASE("B14: the selected algorithm, not the size, decides whose a value is") {
    const Deviations original = as_the_original();
    const Deviations fixed = only(&Deviations::selected_algorithm_takes_integral);
    CHECK(integral_owner(12.0F, kPid, original) == IntegralOwner::HybridTrim);
    CHECK(integral_owner(12.0F, kPid, fixed) == IntegralOwner::Pid);
    CHECK(integral_owner(12.0F, kHybrid, fixed) == IntegralOwner::HybridTrim);
    CHECK(integral_owner(40.0F, kHybrid, original) == IntegralOwner::Pid);
    CHECK_FALSE(integral_owner(40.0F, kHybrid, fixed).has_value());
    CHECK(integral_owner(5.0F, kPid, original) == IntegralOwner::HybridTrim);
    CHECK_FALSE(integral_owner(5.0F, kPid, fixed).has_value());
    for (const Deviations& deviations : {original, fixed}) {
        CHECK(integral_owner(80.0F, kPid, deviations) == IntegralOwner::Pid);
        CHECK_FALSE(integral_owner(80.1F, kPid, deviations).has_value());
        CHECK_FALSE(integral_owner(-15.1F, kHybrid, deviations).has_value());
        CHECK_FALSE(integral_owner(kNan, kPid, deviations).has_value());
        CHECK_FALSE(integral_owner(kNan, kHybrid, deviations).has_value());
    }
}

struct StoreRig {
    explicit StoreRig(const Deviations& deviations) : store(deviations, kSetupMs) {}
    /// One pass; the value restored in it, or NaN.
    float pass(std::uint32_t now_ms, std::uint32_t unix_s, float rtc = 42.0F, const IntegralUse& use = kPid) {
        const IntegralMoment moment{.now_ms = now_ms, .unix_time_s = unix_s, .network = true};
        const auto restored = store.restore(moment, rtc, use);
        order = store.save(moment, present);
        return restored.has_value() ? restored->value : kNan;
    }
    Result message(std::uint32_t now_ms, const std::string& text) { return store.take_message(now_ms, text, kPid); }

    IntegralStore store;
    IntegralStore::SaveOrder order;
    float present = 30.0F;
};

TEST_CASE("store: without a message the copy in RTC memory is used after 10 s, once") {
    StoreRig rig(Deviations{});
    CHECK(std::isnan(rig.pass(kStartOverMs - 1, 0)));
    CHECK_FALSE(rig.order.write_rtc);
    CHECK(rig.pass(kStartOverMs, 0) == 42.0F);
    CHECK(rig.order.write_rtc);
    CHECK(rig.order.publish);
    CHECK(std::isnan(rig.pass(kStartOverMs + 250, 0)));
    CHECK_FALSE(rig.order.publish);
    CHECK(rig.message(kStartOverMs + 500, "44.5;1790000000") == Result::NotNeeded);
}

TEST_CASE("store: a copy that does not fit is left alone") {
    StoreRig rig(Deviations{});
    CHECK(std::isnan(rig.pass(kStartOverMs, 0, 81.0F)));
    CHECK(std::isnan(rig.pass(kStartOverMs + 250, 0, 42.0F)));
}

TEST_CASE("RTC memory: kept only after a restart by software or by the task watchdog") {
    CHECK(integral_after_start(RestartCause::Software, 42.0F) == 42.0F);
    CHECK(integral_after_start(RestartCause::TaskWatchdog, -3.5F) == -3.5F);
    for (const float rubbish : {42.0F, -1e30F, kNan, std::numeric_limits<float>::infinity()}) {
        const float memory = integral_after_start(RestartCause::Other, rubbish);
        CHECK(memory == 0.0F);
        CHECK(integral_after_start(RestartCause::Software, memory) == 0.0F);  // the next restart
    }
}

TEST_CASE("store: the copy is 0 after a power loss: nothing for the PID, no trim for Hybrid") {
    for (const Deviations& deviations : {Deviations{}, as_the_original()}) {
        IntegralStore hybrid(deviations, kSetupMs);
        const auto trim = hybrid.restore({.now_ms = kStartOverMs, .unix_time_s = 0, .network = true}, 0.0F, kHybrid);
        REQUIRE(trim.has_value());
        CHECK(trim->owner == IntegralOwner::HybridTrim);
        CHECK(trim->value == 0.0F);
        IntegralStore pid(deviations, kSetupMs);
        const auto integral = pid.restore({.now_ms = kStartOverMs, .unix_time_s = 0, .network = true}, 0.0F, kPid);
        CHECK((!integral.has_value() ||
               integral->owner == IntegralOwner::HybridTrim));  // the original does not ask who heats
    }
}

TEST_CASE("store: a message in time wins over the copy") {
    StoreRig rig(Deviations{});
    CHECK(rig.message(6000, "junk") == Result::Unreadable);
    CHECK(rig.message(6000, "90;1790000000") == Result::Unreadable);
    CHECK(rig.message(6000, "44.5;1789956800") == Result::Accepted);  // 12 h old
    CHECK(rig.message(6100, "50;1790000000") == Result::NotNeeded);
    CHECK(rig.pass(6250, kNowS) == 44.5F);
    CHECK(rig.order.write_rtc);
    CHECK(std::isnan(rig.pass(kStartOverMs, kNowS)));
}

TEST_CASE("B78: a message without a time counts as not received") {
    for (const char* text : {"44.5", "44.5;0", "44.5;", "44.5;soon"}) {
        CAPTURE(text);
        StoreRig original(as_the_original());
        StoreRig fixed(only(&Deviations::stored_integral_stays_usable));
        for (StoreRig* rig : {&original, &fixed}) {
            CHECK(rig->message(6000, text) == Result::WithoutTime);
            CHECK(std::isnan(rig->pass(6250, kNowS)));
        }
        CHECK(original.order.write_rtc);  // it writes the start value over the copy
        CHECK_FALSE(fixed.order.write_rtc);
        CHECK(std::isnan(original.pass(kStartOverMs, kNowS)));
        CHECK(fixed.pass(kStartOverMs, kNowS) == 42.0F);
    }
    StoreRig rig(Deviations{});
    CHECK(rig.message(6000, "44.5") == Result::WithoutTime);
    CHECK(rig.message(7000, "45.5;1790000000") == Result::Accepted);
    CHECK(rig.pass(7250, kNowS) == 45.5F);
}

TEST_CASE("store: a waiting message with a time before 2025 is too old once the clock is set") {
    StoreRig rig(Deviations{});
    CHECK(rig.message(6000, "44.5;1700000000") == Result::Accepted);
    CHECK(std::isnan(rig.pass(20'000, 1'700'000'010)));  // this is not yet a clock that is set
    CHECK_FALSE(rig.order.write_rtc);
    CHECK(rig.pass(20'250, kNowS) == 42.0F);
}

TEST_CASE("B78: a message that is too old leaves the copy in play") {
    for (const char* text : {"44.5;1789956799", "44.5;1790000001"}) {  // 12 h and 1 s old, from the future
        StoreRig original(as_the_original());
        StoreRig fixed(only(&Deviations::stored_integral_stays_usable));
        for (StoreRig* rig : {&original, &fixed}) {
            CHECK(rig->message(6000, text) == Result::Accepted);
            CHECK(std::isnan(rig->pass(6250, kNowS)));
        }
        CHECK(std::isnan(original.pass(kStartOverMs, kNowS)));
        CHECK(fixed.pass(kStartOverMs, kNowS) == 42.0F);
    }
}

TEST_CASE("B78: nothing is saved over the copies while a message waits for the clock") {
    StoreRig original(as_the_original());
    StoreRig fixed(only(&Deviations::stored_integral_stays_usable));
    for (StoreRig* rig : {&original, &fixed}) {
        CHECK(rig->message(6000, "44.5;1790000000") == Result::Accepted);
        CHECK(std::isnan(rig->pass(20'000, 0)));
    }
    CHECK(original.order.publish);
    CHECK_FALSE(fixed.order.write_rtc);
    CHECK(std::isnan(fixed.pass(125'999, 0)));
    CHECK(fixed.pass(126'000, 0) == 42.0F);  // the clock did not come within 120 s
    CHECK(fixed.order.write_rtc);
}

TEST_CASE("B78: the message is used as soon as the clock is set") {
    StoreRig rig(Deviations{});
    CHECK(rig.message(6000, "44.5;1790000000") == Result::Accepted);
    CHECK(std::isnan(rig.pass(20'000, 7)));
    CHECK(rig.pass(20'250, kNowS + 30) == 44.5F);
}

TEST_CASE("store: a message that no longer fits after a change of the algorithm gives way to the copy") {
    StoreRig rig(Deviations{});
    CHECK(rig.message(6000, "44.5;1790000000") == Result::Accepted);
    CHECK(rig.pass(kStartOverMs, kNowS, 4.0F, kHybrid) == 4.0F);
}

TEST_CASE("store: published when it moved by more than 0.1") {
    StoreRig rig(Deviations{});
    (void)rig.pass(kStartOverMs, 0);
    rig.present = 30.09F;
    (void)rig.pass(kStartOverMs + 250, 0);
    CHECK_FALSE(rig.order.publish);
    rig.present = 30.11F;
    (void)rig.pass(kStartOverMs + 500, 0);
    CHECK(rig.order.publish);
    rig.present = 30.02F;  // counted from the last published value
    (void)rig.pass(kStartOverMs + 750, 0);
    CHECK_FALSE(rig.order.publish);
}

TEST_CASE("store: a step of exactly 0.1 is not published, in single precision") {
    StoreRig rig(Deviations{});
    rig.present = 0.0F;
    (void)rig.pass(kStartOverMs, 0);
    rig.present = 0.1F;
    (void)rig.pass(kStartOverMs + 250, 0);
    CHECK_FALSE(rig.order.publish);
    rig.present = std::nextafter(0.1F, 1.0F);
    (void)rig.pass(kStartOverMs + 500, 0);
    CHECK(rig.order.publish);
}

TEST_CASE("store: an integral that is not finite is not saved, and good ones are saved again") {
    for (const float odd : {kNan, std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity()}) {
        StoreRig original(as_the_original());
        StoreRig fixed(only(&Deviations::only_finite_integral_saved));
        for (StoreRig* rig : {&original, &fixed}) {
            rig->present = odd;
            (void)rig->pass(kStartOverMs, 0);
            CHECK_FALSE(rig->order.publish);
        }
        CHECK(original.order.write_rtc);
        CHECK_FALSE(fixed.order.write_rtc);
        int published = 0;
        for (std::uint32_t pass = 1; pass < 20; ++pass) {
            original.present = fixed.present = 30.0F + static_cast<float>(pass);
            (void)original.pass(kStartOverMs + (pass * 250), 0);
            CHECK_FALSE(original.order.publish);
            (void)fixed.pass(kStartOverMs + (pass * 250), 0);
            published += fixed.order.publish ? 1 : 0;
        }
        CHECK(published == 19);
    }
}

TEST_CASE("store: an integral that is not finite later on, all fixes on") {
    StoreRig rig(Deviations{});
    (void)rig.pass(kStartOverMs, 0);
    rig.present = kNan;
    (void)rig.pass(kStartOverMs + 4'000'000, 0);  // also not when the hourly publication is due
    CHECK_FALSE(rig.order.publish);
    CHECK_FALSE(rig.order.write_rtc);
    rig.present = 30.0F;
    (void)rig.pass(kStartOverMs + 4'000'250, 0);
    CHECK(rig.order.publish);
}

TEST_CASE("B78: a steady value is published again every hour") {
    constexpr std::uint32_t kHourMs = 3'600'000;
    StoreRig original(as_the_original());
    StoreRig fixed(only(&Deviations::stored_integral_stays_usable));
    int published = 0;
    for (std::uint32_t minute = 0; minute <= 13 * 60; ++minute) {
        (void)original.pass(kStartOverMs + (minute * 60'000), 0);
        CHECK(original.order.publish == (minute == 0));
        (void)fixed.pass(kStartOverMs + (minute * 60'000), 0);
        published += fixed.order.publish ? 1 : 0;
    }
    CHECK(published == 14);
    (void)fixed.pass(kStartOverMs + (14 * kHourMs) - 1, 0);
    CHECK_FALSE(fixed.order.publish);
}

TEST_CASE("B15: saving goes on after 24.9 days") {
    constexpr std::uint32_t kLate = kStartOverMs + 0x80000000U;
    StoreRig original(as_the_original());
    StoreRig fixed(only(&Deviations::integral_saving_latched));
    for (StoreRig* rig : {&original, &fixed}) {
        (void)rig->pass(kStartOverMs, 0);
        (void)rig->pass(kLate + 1, 0);
    }
    CHECK_FALSE(original.order.write_rtc);
    CHECK(fixed.order.write_rtc);
    CHECK(original.message(kLate + 1, "44.5;1790000000") == Result::Accepted);
    CHECK(fixed.message(kLate + 1, "44.5;1790000000") == Result::NotNeeded);
}

}  // namespace
