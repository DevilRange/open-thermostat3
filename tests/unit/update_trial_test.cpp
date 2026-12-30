// The rules of the trial with simulated time (F08, section 5).
#include <doctest/doctest.h>

#include <algorithm>

#include "healthy.h"
#include "ot3/update/trial.h"

namespace {

using namespace ot3::update;

constexpr std::uint32_t kStart = 0xFFFFF000;  // the counter of milliseconds wraps during the trial

struct End {
    Verdict verdict = Verdict::Wait;
    ReturnReason reason = ReturnReason::None;
    std::uint32_t second = 0;

    bool operator==(const End&) const = default;
};

/// A trial whose control makes its first pass at `first_pass` seconds; `change` alters the health at each second.
template <typename Change>
End run(Change change, bool needs_stm32 = true, std::uint32_t first_pass = 0) {
    Trial trial(kStart, needs_stm32);
    Health health = ot3::test::kHealthy;
    for (std::uint32_t second = 0; second < 2000; ++second) {
        health.control_passes += second >= first_pass ? 1 : 0;
        change(health, second);
        const Verdict verdict = trial.judge(kStart + (second * 1000), health);
        if (verdict != Verdict::Wait) {
            return {verdict, trial.reason(), second};
        }
    }
    return {};
}

TEST_CASE("trial: a good version is confirmed after 60 s of control, not earlier") {
    CHECK(run([](Health&, std::uint32_t) {}) == End{Verdict::Confirm, ReturnReason::None, 60});
    CHECK(run([](Health&, std::uint32_t) {}, true, 7) == End{Verdict::Confirm, ReturnReason::None, 67});
}

TEST_CASE("trial: what must be true after 60 s") {
    CHECK(run([](Health& health, std::uint32_t) { health.is_storage_working = false; }) ==
          End{Verdict::Return, ReturnReason::Settings, 60});
    CHECK(run([](Health& health, std::uint32_t) { health.has_stm32_answered = false; }) ==
          End{Verdict::Return, ReturnReason::Stm32, 60});
    // In time, and not needed because it did not answer before either.
    CHECK(run([](Health& health, std::uint32_t second) { health.has_stm32_answered = second >= 60; }).verdict ==
          Verdict::Confirm);
    CHECK(run([](Health& health, std::uint32_t) { health.has_stm32_answered = false; }, false).verdict ==
          Verdict::Confirm);
}

TEST_CASE("trial: a control that stops ends it at once") {
    CHECK(run([](Health&, std::uint32_t) {}, true, 5000) == End{Verdict::Return, ReturnReason::Crash, 60});
    CHECK(run([](Health& health, std::uint32_t second) { health.control_passes = second < 20 ? second + 1 : 20; }) ==
          End{Verdict::Return, ReturnReason::Crash, 29});
    CHECK(run([](Health&, std::uint32_t) {}, true, 59).second == 119);
}

TEST_CASE("trial: ten minutes for the network and the web page") {
    for (const std::uint32_t second : {61U, 599U, 600U}) {
        CHECK(run([second](Health& health, std::uint32_t now) { health.is_connected = now >= second; }) ==
              End{Verdict::Confirm, ReturnReason::None, second});
        CHECK(run([second](Health& health, std::uint32_t now) { health.is_web_answering = now >= second; }) ==
              End{Verdict::Confirm, ReturnReason::None, second});
    }
    CHECK(run([](Health& health, std::uint32_t) { health.is_connected = false; }) ==
          End{Verdict::Return, ReturnReason::Wifi, 600});
    CHECK(run([](Health& health, std::uint32_t) { health.is_web_answering = false; }) ==
          End{Verdict::Return, ReturnReason::Web, 600});
    // The STM32 must still have answered while the network is waited for, and the control must go on.
    CHECK(run([](Health& health, std::uint32_t) {
              health.is_connected = false;
              health.control_passes = std::min(health.control_passes, 291U);
          }) == End{Verdict::Return, ReturnReason::Crash, 300});
}

TEST_CASE("trial: without a stored network the hotspot counts instead") {
    CHECK(run([](Health& health, std::uint32_t) { health.has_network = false; }) ==
          End{Verdict::Return, ReturnReason::Wifi, 600});
    CHECK(run([](Health& health, std::uint32_t) {
              health.has_network = false;
              health.is_connected = false;
              health.is_hotspot_up = true;
          }) == End{Verdict::Confirm, ReturnReason::None, 60});
    CHECK(run([](Health& health, std::uint32_t) {
              health.is_connected = false;
              health.is_hotspot_up = true;  // set-up mode beside a network that does not work
          }).reason == ReturnReason::Wifi);
}

TEST_CASE("trial: seconds that are left") {
    Trial trial(kStart, true);
    CHECK(trial.seconds_left(kStart + 30'000) == 600);  // the control has not begun yet
    Health health = ot3::test::kHealthy;
    health.control_passes = 1;
    CHECK(trial.judge(kStart + 30'000, health) == Verdict::Wait);
    CHECK(trial.seconds_left(kStart + 30'000) == 600);
    CHECK(trial.seconds_left(kStart + 90'500) == 539);
    CHECK(trial.seconds_left(kStart + 629'000) == 1);
    CHECK(trial.seconds_left(kStart + 700'000) == 1);
}

}  // namespace
