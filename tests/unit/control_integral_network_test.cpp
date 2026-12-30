// B155: what the network has to do with the integral that is kept over a restart.
#include <doctest/doctest.h>

#include <algorithm>
#include <limits>
#include <random>
#include <vector>

#include "original_behaviour.h"
#include "ot3/integral_store.h"

namespace {

using namespace ot3::control;
using ot3::Deviations;
using ot3::test::as_the_original;
using ot3::test::only;

constexpr std::uint32_t kPassMs = 250;
constexpr std::uint32_t kSecondMs = 1000;
constexpr std::uint32_t kMinuteMs = 60 * kSecondMs;
constexpr std::uint32_t kHourMs = 60 * kMinuteMs;
constexpr std::uint32_t kNever = std::numeric_limits<std::uint32_t>::max();
constexpr std::uint32_t kNowS = 1'790'000'000;

Deviations all_but_this() {
    Deviations deviations;
    deviations.integral_kept_without_network = false;
    return deviations;
}

/// A thermostat from its start on, with an integral that the test moves.
struct Device {
    explicit Device(const Deviations& deviations, float rtc) : rtc_c(rtc), store(deviations, 0) {}

    void run_until(std::uint32_t end_ms, bool network) {
        for (; now_ms < end_ms; now_ms += kPassMs) {
            pass(network);
        }
    }
    void pass(bool network) {
        const IntegralMoment moment{.now_ms = now_ms, .unix_time_s = unix_time_s, .network = network};
        if (const auto restored = store.restore(moment, rtc_c, use)) {
            integral_c = restored->value;
            restored_ms.push_back(now_ms);
        }
        order = store.save(moment, integral_c);
        rtc_c = order.write_rtc ? integral_c : rtc_c;
        published += order.publish ? 1 : 0;
    }

    void set_by_user(float value_c, IntegralOwner owner = IntegralOwner::Pid) {
        store.end_restoring(owner, use);
        integral_c = value_c;
    }

    float integral_c = 30.0F;
    float rtc_c;
    std::uint32_t now_ms = 0;
    std::uint32_t unix_time_s = 0;
    IntegralUse use{.selected = Algorithm::Pid, .cap_c = 80};
    IntegralStore store;
    IntegralStore::SaveOrder order;
    std::vector<std::uint32_t> restored_ms;
    int published = 0;
};

TEST_CASE("B155: after a restart the copy comes back once the start is over, whenever the network comes") {
    struct Case {
        std::uint32_t network_ms;
        std::vector<std::uint32_t> original_ms;  // when the original restores the copy
    };
    constexpr std::uint32_t kStartIsOverMs = 10 * kSecondMs;
    const std::vector<Case> cases = {{4 * kSecondMs, {kStartIsOverMs}},
                                     {15 * kSecondMs, {15 * kSecondMs}},
                                     {82 * kMinuteMs, {82 * kMinuteMs}},
                                     {kNever, {}}};
    for (const Case& now : cases) {
        CAPTURE(now.network_ms);
        for (const Deviations& deviations : {as_the_original(), all_but_this()}) {
            Device original(deviations, 52.0F);
            original.run_until(std::min(now.network_ms, 2 * kHourMs), false);
            original.run_until(2 * kHourMs, true);
            CHECK(original.restored_ms == now.original_ms);
        }
        for (const Deviations& deviations : {only(&Deviations::integral_kept_without_network), Deviations{}}) {
            Device fixed(deviations, 52.0F);
            fixed.run_until(std::min(now.network_ms, 2 * kHourMs), false);
            fixed.run_until(2 * kHourMs, true);
            CHECK(fixed.restored_ms == std::vector<std::uint32_t>{kStartIsOverMs});
        }
    }
}

TEST_CASE("B155: a restart after 5 h without a network finds the present value") {
    for (const bool is_fixed : {false, true}) {
        const Deviations deviations = is_fixed ? only(&Deviations::integral_kept_without_network) : as_the_original();
        Device before(deviations, 52.0F);
        before.run_until(kMinuteMs, true);
        before.integral_c = 21.0F;
        before.run_until(5 * kHourMs, false);
        Device after(deviations, before.rtc_c);
        after.run_until(kMinuteMs, true);
        CHECK(after.integral_c == (is_fixed ? 21.0F : 52.0F));
    }
}

TEST_CASE("B155: after a power cut the network does not set the trim of Hybrid back to 0") {
    for (const bool is_fixed : {false, true}) {
        Device device(is_fixed ? only(&Deviations::integral_kept_without_network) : as_the_original(), 0.0F);
        device.use.selected = Algorithm::Hybrid;
        device.integral_c = 0.0F;
        device.run_until(kMinuteMs, false);
        device.integral_c = 3.0F;
        device.run_until(82 * kMinuteMs, false);
        device.pass(true);
        CHECK(device.integral_c == (is_fixed ? 3.0F : 0.0F));
    }
}

TEST_CASE("B155: a message that waits for the clock is given up after 120 s, also without a network") {
    for (const bool is_fixed : {false, true}) {
        Device device(is_fixed ? Deviations{} : all_but_this(), 52.0F);
        device.run_until(6 * kSecondMs, true);
        CHECK(device.store.take_message(device.now_ms, "44.5;1790000000", device.use) ==
              IntegralStore::MessageResult::Accepted);
        device.run_until(8 * kSecondMs, true);
        device.run_until(82 * kMinuteMs, false);
        CHECK(device.integral_c == (is_fixed ? 52.0F : 30.0F));
        device.unix_time_s = kNowS + 3600;
        device.integral_c = 24.0F;
        device.pass(true);
        CHECK(device.integral_c == (is_fixed ? 24.0F : 44.5F));
    }
}

TEST_CASE("B155: without a network nothing is published, and nothing counts as published") {
    for (const Deviations& deviations : {only(&Deviations::integral_kept_without_network), Deviations{}}) {
        Device device(deviations, 0.0F);
        device.run_until(kHourMs, false);
        CHECK(device.order.write_rtc);
        CHECK(device.published == 0);
        device.pass(true);
        CHECK(device.published == 1);
        device.integral_c = 35.0F;
        device.run_until(2 * kHourMs, false);
        CHECK(device.published == 1);
        device.pass(true);
        CHECK(device.published == 2);
    }
    // The first value of a network that is not finite ends the publishing in the original (B78), one without does not.
    Device device(only(&Deviations::integral_kept_without_network), 0.0F);
    device.run_until(kMinuteMs, false);
    device.integral_c = std::numeric_limits<float>::quiet_NaN();
    device.pass(false);
    device.integral_c = 30.0F;
    device.pass(true);
    CHECK(device.published == 1);
}

/// Two thermostats with the same course of integral, messages, clock and network. The copy in RTC memory may only
/// differ while there is no network.
void compare(Device& original, Device& fixed, std::mt19937& random, bool loses_network) {
    constexpr std::uint32_t kRunMs = 3 * kHourMs;
    constexpr std::uint32_t kAllRestoredMs = 131 * kSecondMs;
    bool network = true;
    while (original.now_ms < kRunMs) {
        if (loses_network && original.now_ms > kAllRestoredMs && random() % 2000 == 0) {
            network = !network;
        }
        const bool has_message = network && random() % 100 == 0;
        const std::uint32_t unix_time_s = original.now_ms > 90 * kSecondMs ? kNowS + (original.now_ms / 1000) : 0;
        const float change_c = static_cast<float>(random() % 5) * 0.03F;
        for (Device* device : {&original, &fixed}) {
            device->unix_time_s = unix_time_s;
            device->integral_c = device->integral_c > 60.0F ? 20.0F : device->integral_c + change_c;
            if (has_message) {
                (void)device->store.take_message(device->now_ms, "44.5;1790000000", device->use);
            }
            device->pass(network);
            device->now_ms += kPassMs;
        }
        REQUIRE(original.integral_c == fixed.integral_c);
        REQUIRE(original.order.publish == fixed.order.publish);
        REQUIRE((!network || original.rtc_c == fixed.rtc_c));
    }
}

TEST_CASE("B155, side effects: no difference with a network at the start, unless a restart follows a time without") {
    std::mt19937 random(155);
    for (int run = 0; run < 8; ++run) {
        CAPTURE(run);
        const float rtc_c = run % 3 == 0 ? 0.0F : 52.0F;
        Device original(as_the_original(), rtc_c);
        Device fixed(only(&Deviations::integral_kept_without_network), rtc_c);
        compare(original, fixed, random, run % 2 == 1);
        Device others(all_but_this(), rtc_c);
        Device all(Deviations{}, rtc_c);
        compare(others, all, random, run % 2 == 1);
    }
}

TEST_CASE("B155: the copy in RTC memory does not replace what the user sets in the first 10 s") {
    for (const std::uint32_t set_ms : {5 * kSecondMs, 10 * kSecondMs - kPassMs}) {
        for (const bool is_fixed : {false, true}) {
            Device device(is_fixed ? only(&Deviations::integral_kept_without_network) : all_but_this(), 41.0F);
            device.run_until(set_ms, true);
            device.set_by_user(50.0F);
            device.pass(true);
            CHECK(device.rtc_c == (is_fixed ? 50.0F : 41.0F));  // so another restart now does not lose it
            device.run_until(kMinuteMs, true);
            CHECK(device.integral_c == (is_fixed ? 50.0F : 41.0F));

            Device after(Deviations{}, device.rtc_c);
            after.run_until(kMinuteMs, true);
            CHECK(after.integral_c == device.integral_c);
        }
    }
}

TEST_CASE("B155: a message that waits for the clock does not replace what the user sets meanwhile") {
    constexpr std::uint32_t kMessageMs = 10 * kSecondMs - kPassMs;
    constexpr std::uint32_t kClockMs = 129 * kSecondMs + kPassMs;
    for (const std::uint32_t set_ms : {60 * kSecondMs, 129 * kSecondMs}) {
        for (const bool is_fixed : {false, true}) {
            Device device(is_fixed ? Deviations{} : all_but_this(), 41.0F);
            device.run_until(kMessageMs, true);
            CHECK(device.store.take_message(device.now_ms, "44.5;1790000000", device.use) ==
                  IntegralStore::MessageResult::Accepted);
            device.run_until(set_ms, true);
            device.set_by_user(50.0F);
            device.run_until(kClockMs, true);
            device.unix_time_s = kNowS + 60;
            device.run_until(5 * kMinuteMs, true);
            CHECK(device.integral_c == (is_fixed ? 50.0F : 44.5F));
        }
    }
}

TEST_CASE("B155: a message that arrives after the user has set the integral is not needed") {
    Device device(Deviations{}, 41.0F);
    device.unix_time_s = kNowS + 60;
    device.run_until(5 * kSecondMs, true);
    device.set_by_user(50.0F);
    CHECK(device.store.take_message(device.now_ms, "44.5;1790000000", device.use) ==
          IntegralStore::MessageResult::NotNeeded);
    device.run_until(kMinuteMs, true);
    CHECK(device.integral_c == 50.0F);
}

TEST_CASE("B155: an integral of the PID that the user sets while Hybrid runs does not cost Hybrid its trim") {
    Device device(Deviations{}, 3.5F);
    device.use.selected = Algorithm::Hybrid;
    device.integral_c = 0.0F;
    device.run_until(5 * kSecondMs, true);
    device.store.end_restoring(IntegralOwner::Pid, device.use);
    device.run_until(kMinuteMs, true);
    CHECK(device.integral_c == 3.5F);

    Device trim(Deviations{}, 3.5F);
    trim.use.selected = Algorithm::Hybrid;
    trim.set_by_user(1.0F, IntegralOwner::HybridTrim);
    trim.run_until(kMinuteMs, true);
    CHECK(trim.integral_c == 1.0F);
}

}  // namespace
