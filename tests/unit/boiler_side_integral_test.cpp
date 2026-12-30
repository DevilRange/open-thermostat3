// The integral that is kept over a restart, between the store, the two controllers and the orders.
#include <doctest/doctest.h>

#include <cstdint>
#include <utility>

#include "boiler_side_task.h"
#include "ot3/boiler_side.h"

namespace ot3 {
namespace {

using control::Algorithm;
using link::MessageType;
using test::Task;

constexpr std::uint32_t kStartIsOverMs = 10'000;

TEST_CASE("boiler side: the integral comes back to the controller that it belongs to") {
    for (const Algorithm algorithm : {Algorithm::Pid, Algorithm::Hybrid}) {
        Task task;
        task.orders.heating.algorithm = algorithm;
        (void)task.pass(kStartIsOverMs);
        const bool hybrid = algorithm == Algorithm::Hybrid;
        const float stored = hybrid ? 3.5F : 44.0F;
        const float pid_before = task.side.controller().pid().integral();
        const BoilerSide::IntegralResult result = task.integral_pass(0, stored);
        CHECK(result.value == stored);
        CHECK(result.order.write_rtc);
        CHECK(result.order.publish);
        CHECK(task.hybrid.trim_k == (hybrid ? 3.5F : 0.0F));
        CHECK(task.side.controller().pid().integral() == (hybrid ? pid_before : 44.0F));
    }
}

TEST_CASE("boiler side: what the user sets stays, for the PID and for Hybrid") {
    for (const Algorithm algorithm : {Algorithm::Pid, Algorithm::Hybrid}) {
        const bool hybrid = algorithm == Algorithm::Hybrid;
        const control::RestoredIntegral set{
            .value = hybrid ? 1.5F : 50.0F,
            .owner = hybrid ? control::IntegralOwner::HybridTrim : control::IntegralOwner::Pid};
        Task task;
        task.orders.heating.algorithm = algorithm;
        (void)task.pass();
        task.side.set_integral_by_user(set, task.hybrid);
        CHECK((hybrid ? task.hybrid.trim_k : task.side.controller().pid().integral()) == set.value);
        task.now_ms += kStartIsOverMs;
        const BoilerSide::IntegralResult result = task.integral_pass(0, hybrid ? 3.5F : 44.0F);
        CHECK(result.value == set.value);
        CHECK(result.order.write_rtc);
    }
}

TEST_CASE("boiler side: a stored integral above the present highest flow setpoint is not used") {
    for (const float stored : {55.0F, 70.0F}) {
        Task task;
        (void)task.answer(MessageType::ReadAck, link::data_id::kMaxChSetpoint, 0x3C00);  // 60
        (void)task.pass(kStartIsOverMs);
        const float before = task.side.controller().pid().integral();
        CHECK(task.integral_pass(0, stored).value == (stored == 55.0F ? stored : before));
    }
}

TEST_CASE("boiler side: the integral of the algorithm that ran is saved, not that of a new setting") {
    Task task;
    task.hybrid.trim_k = 2.0F;
    (void)task.pass(kStartIsOverMs);
    CHECK(task.integral_pass(0, 44.0F).value == 44.0F);
    task.orders.heating.algorithm = Algorithm::Hybrid;
    task.orders.room.valid = false;  // so the new algorithm does not run yet
    task.change_settings();
    (void)task.pass();
    CHECK(task.integral_pass(0, 0.0F).value == doctest::Approx(44.0).epsilon(0.01));
    task.orders.room.valid = true;
    (void)task.pass();
    CHECK(task.integral_pass(0, 0.0F).value == 2.0F);
}

TEST_CASE("boiler side: the integral of the retained message") {
    Task task;
    (void)task.pass();
    CHECK(task.side.take_integral_message(task.now_ms, "44.5;1790000000") ==
          control::IntegralStore::MessageResult::Accepted);
    CHECK(task.integral_pass(1'790'000'100).value == 44.5F);
}

TEST_CASE("boiler side: a retained message that comes before the first orders is judged with them") {
    using Result = control::IntegralStore::MessageResult;
    struct Case {
        Algorithm algorithm;
        const char* text;
        Result result;
        float integral;
    };
    constexpr float kOwn = 30.0F;  // of the PID after the start
    for (const Case& now : {Case{Algorithm::Hybrid, "3.2;1790000000", Result::Accepted, 3.2F},
                            Case{Algorithm::Hybrid, "38;1790000000", Result::Unreadable, 0.0F},
                            Case{Algorithm::Pid, "38;1790000000", Result::Accepted, 38.0F},
                            Case{Algorithm::Pid, "45;1790000000", Result::Unreadable, kOwn}}) {
        CAPTURE(now.text);
        Task task;
        const control::Orders orders = std::exchange(task.orders, {});
        CHECK_FALSE(task.side.take_integral_message(task.now_ms, now.text).has_value());
        CHECK_FALSE(task.integral_pass(1'790'000'100).early_message.has_value());
        task.orders = orders;
        task.orders.heating.algorithm = now.algorithm;
        task.orders.heating.ch_max_c = 40.0F;
        task.orders.room.raw_c = task.orders.heating.room_setpoint_c;  // so the integral does not move
        (void)task.pass();
        const BoilerSide::IntegralResult result = task.integral_pass(1'790'000'100);
        CHECK(result.early_message == now.result);
        CHECK(result.value == now.integral);
        CHECK_FALSE(task.integral_pass(1'790'000'100).early_message.has_value());
    }
}

TEST_CASE("boiler side: of several early messages the newest counts, as of the time when it arrived") {
    using Result = control::IntegralStore::MessageResult;
    for (const std::uint32_t arrives_ms : {kStartIsOverMs - 1, kStartIsOverMs}) {
        Task task;
        const control::Orders orders = std::exchange(task.orders, {});
        CHECK_FALSE(task.side.take_integral_message(task.now_ms, "35;1790000000").has_value());
        task.now_ms += arrives_ms;
        CHECK_FALSE(task.side.take_integral_message(task.now_ms, "36.0000000000;1790000000").has_value());
        CHECK(task.side.take_integral_message(task.now_ms, "37.0000000000;1790000000 ") == Result::Unreadable);
        task.orders = orders;
        (void)task.pass(5000);
        const BoilerSide::IntegralResult result = task.integral_pass(1'790'000'100);
        const bool in_time = arrives_ms < kStartIsOverMs;
        CHECK(result.early_message == (in_time ? Result::Accepted : Result::NotNeeded));
        CHECK((result.value == 36.0F) == in_time);
    }
}

}  // namespace
}  // namespace ot3
