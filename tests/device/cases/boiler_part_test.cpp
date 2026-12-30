// The control of core/ in the OpenTherm task: what goes in and out of it. How it controls is tested in core/.
#include "boiler_part.h"

#include <doctest/doctest.h>

#include <cmath>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>

#include "cases/boiler_bench.h"
#include "kept_integral.h"
#include "ot3/integral_text.h"
#include "ot3/ot_frame.h"

namespace {

using ot3::app::BoilerInput;
using ot3::control::HeatingMode;
using ot3::device_test::BoilerBench;

BoilerInput orders_to_heat() {
    BoilerInput input;
    input.orders.revision = 1;
    input.orders.heating.mode = HeatingMode::Manual;
    input.orders.mode = {.ch_enable = true, .manual = true, .manual_setpoint_c = 45.0F};
    return input;
}

}  // namespace

TEST_CASE("nothing goes to the boiler before the main loop has given its orders") {
    BoilerBench::run({}, [](BoilerBench& bench) {
        CHECK(bench.work_until(5'000).empty());
        CHECK_FALSE(bench.part.state().flow_cap_c.has_value());
        CHECK_FALSE(bench.part.state().stm32_has_answered);
        const std::uint32_t passes = bench.part.state().passes;
        CHECK(passes > 0);
        bench.part.tell(orders_to_heat());
        CHECK_FALSE(bench.work_until(10'000).empty());
        CHECK(bench.part.state().flow_target_c == 45.0F);
        CHECK(bench.part.state().requests.heating);
        CHECK(bench.part.state().passes > passes);
        CHECK(bench.part.state().stm32_has_answered);
    });
}

TEST_CASE("the main loop sees what the link has learned about the boiler once per hour, as it is stored") {
    constexpr std::uint32_t kHourMs = 3'600'000;
    ot3::link::CapabilityRecord learned;
    BoilerBench::run({}, [&](BoilerBench& bench) {
        bench.part.tell(orders_to_heat());
        bench.work_until(kHourMs - 1'000);
        CHECK(bench.part.state().capabilities == ot3::link::CapabilityRecord{});
        bench.work_until(kHourMs + 2'000);
        learned = bench.part.state().capabilities;
    });
    CHECK(learned.unsupported == 1U << 1U);  // the second of CapabilityMap::kIds
    BoilerBench::run(learned, [&](BoilerBench& bench) { CHECK(bench.part.state().capabilities == learned); });
}

TEST_CASE("Hybrid: what it has learned comes back after a restart, and a curve set by hand clears the learned one") {
    constexpr std::uint32_t kHourMs = 3'600'000;
    const ot3::hybrid::LearnedValues stored{
        .design_flow_c = 58.5F, .steady_flow_c = 47.0F, .lowest_flow_c = 41.0F, .demand_hours = 12.0F};
    BoilerBench::run({}, [&](BoilerBench& bench) {
        bench.part.start(0, {}, stored);
        const BoilerInput input = orders_to_heat();
        bench.part.tell(input);
        bench.work_until(kHourMs - 1'000);
        CHECK(bench.part.state().learned.number == 0);
        bench.work_until(kHourMs + 2'000);
        const ot3::app::LearnedByHybrid first = bench.part.state().learned;
        CHECK(first.number == 1);
        CHECK(first.after.curve_edits == 0);
        CHECK(first.values.design_flow_c == stored.design_flow_c);
        CHECK(first.values.steady_flow_c == stored.steady_flow_c);
        CHECK(first.values.lowest_flow_c == stored.lowest_flow_c);
        CHECK(first.values.demand_hours >= stored.demand_hours);

        bench.part.forget_learned_flow();
        bench.part.tell(input);
        bench.work_until(bench.now_ms + 1'000);
        CHECK(bench.part.state().learned.after.curve_edits == 0);  // so the main loop sees that this is out of date
        bench.work_until((2 * kHourMs) + 4'000);
        const ot3::app::LearnedByHybrid second = bench.part.state().learned;
        CHECK(second.number == 2);
        CHECK(second.after.curve_edits == 1);
        CHECK(std::isnan(second.values.design_flow_c));
        CHECK(second.values.steady_flow_c == stored.steady_flow_c);
        CHECK(second.values.demand_hours < 2 * stored.demand_hours);  // not added to themselves (S5)
    });
}

TEST_CASE("Hybrid: learned values from before a reset or an edit are not stored any more") {
    constexpr std::uint32_t kHourMs = 3'600'000;
    const ot3::hybrid::LearnedValues stored{
        .design_flow_c = 58.5F, .steady_flow_c = 47.0F, .lowest_flow_c = 41.0F, .demand_hours = 12.0F};
    BoilerBench::run({}, [&](BoilerBench& bench) {
        bench.part.start(0, {}, stored);
        CHECK_FALSE(bench.part.take_learned().has_value());
        bench.part.tell(orders_to_heat());
        bench.work_until(kHourMs + 2'000);
        const auto first = bench.part.take_learned();
        REQUIRE(first.has_value());
        CHECK(first->design_flow_c == stored.design_flow_c);
        CHECK_FALSE(bench.part.take_learned().has_value());

        bench.work_until((2 * kHourMs) + 4'000);
        bench.part.forget_everything_learned();  // after the hour, before the main loop has looked
        CHECK_FALSE(bench.part.take_learned().has_value());
        bench.part.tell(orders_to_heat());
        bench.work_until((3 * kHourMs) + 6'000);
        const auto after_reset = bench.part.take_learned();
        REQUIRE(after_reset.has_value());
        CHECK(std::isnan(after_reset->design_flow_c));
        CHECK(std::isnan(after_reset->steady_flow_c));
        CHECK(after_reset->demand_hours < stored.demand_hours);
    });
}

TEST_CASE("a warm outside temperature of the boiler is remembered at once (B11)") {
    BoilerBench::run({}, [](BoilerBench& bench) {
        constexpr std::uint32_t kEightDegrees = 0x401B0800U;
        bench.part.tell(orders_to_heat());
        bench.work_until(1'000);
        bench.part.take_answer(bench.now_ms, {.word = kEightDegrees, .status = ot3::link::answer_status::kSuccess});
        bench.work_until(2'000);
        CHECK(bench.part.state().capabilities.outside_was_not_zero);
        CHECK(bench.part.state().capabilities.unsupported == 0);
    });
}

TEST_CASE("a CH max that was removed just before a restart is taken out of the boiler after it (B79)") {
    constexpr std::uint32_t kTenMinutesMs = 600'000;
    const auto highest_flow_written = [](const std::vector<std::uint32_t>& words) {
        int limit_c = 0;
        for (const std::uint32_t word : words) {
            const ot3::link::Frame frame = ot3::link::parse_word(word);
            if (frame.type == ot3::link::MessageType::WriteData &&
                frame.data_id == ot3::link::data_id::kMaxChSetpoint) {
                limit_c = frame.data >> 8U;
            }
        }
        return limit_c;
    };
    const auto set_boiler = [](BoilerBench& bench, std::uint16_t limit) {
        bench.values = {{ot3::link::data_id::kRemoteParameters, 0x0303},
                        {ot3::link::data_id::kChBounds, 0x4B14},  // 75 and 20
                        {ot3::link::data_id::kMaxChSetpoint, limit}};
    };
    ot3::link::CapabilityRecord kept;
    BoilerBench::run({}, [&](BoilerBench& bench) {
        set_boiler(bench, 0x4B00);
        BoilerInput input = orders_to_heat();
        input.orders.heating.ch_max_c = 55.0F;
        bench.part.tell(input);
        CHECK(highest_flow_written(bench.work_until(kTenMinutesMs)) == 55);
        input.orders.heating.ch_max_c = 0.0F;
        ++input.orders.revision;
        bench.part.tell(input);
        CHECK(highest_flow_written(bench.work_until(kTenMinutesMs + 1'000)) == 0);  // too short for its turn
        kept = bench.part.state().capabilities;
    });
    CHECK(kept.ch_limit_c == 55);
    BoilerBench::run(kept, [&](BoilerBench& bench) {
        set_boiler(bench, 0x3700);
        bench.part.tell(orders_to_heat());
        CHECK(highest_flow_written(bench.work_until(kTenMinutesMs)) == 75);
        CHECK(bench.part.state().capabilities.ch_limit_c == 0);
    });
}

TEST_CASE("the integral outlives a restart by software, without any network (B155), but no power cut") {
    using ot3::control::IntegralOwner;
    using ot3::control::RestartCause;
    constexpr std::uint32_t kMinuteMs = 60'000;
    float at_the_end = 0.0F;
    BoilerBench::run({}, [&](BoilerBench& bench) {
        bench.part.start_keeping_integral(RestartCause::Other);
        bench.part.tell(orders_to_heat());
        bench.work_until(kMinuteMs);
        bench.part.set_integral({.value = 52.5F, .owner = IntegralOwner::Pid});
        bench.part.tell(orders_to_heat());
        bench.work_until(2 * kMinuteMs);
        at_the_end = bench.part.state().integral_c;
        CHECK_FALSE(bench.part.take_integral_to_publish().has_value());
        BoilerInput connected = orders_to_heat();
        connected.network = true;
        bench.part.tell(connected);
        bench.work_until(bench.now_ms + 1'000);
        const auto due = bench.part.take_integral_to_publish();
        REQUIRE(due.has_value());
        CHECK(due->view() == "52.5000");  // the clock is not set
        CHECK_FALSE(bench.part.take_integral_to_publish().has_value());
    });
    CHECK(at_the_end == 52.5F);
    const auto after_restart = [&](RestartCause cause) {
        float integral_c = 0.0F;
        BoilerBench::run({}, [&](BoilerBench& bench) {
            bench.part.start_keeping_integral(cause);
            bench.part.tell(orders_to_heat());
            bench.work_until(kMinuteMs);
            integral_c = bench.part.state().integral_c;
        });
        return integral_c;
    };
    CHECK(after_restart(RestartCause::Software) == at_the_end);
    CHECK(after_restart(RestartCause::Other) != at_the_end);
}

TEST_CASE("a retained message with the integral counts, a text that is none does not") {
    constexpr std::uint32_t kNowS = 1'770'000'000;
    const auto integral_with = [&](std::string_view text) {
        float integral_c = 0.0F;
        BoilerBench::run({}, [&](BoilerBench& bench) {
            bench.part.start_keeping_integral(ot3::control::RestartCause::Other);
            BoilerInput input = orders_to_heat();
            input.unix_time_s = kNowS;
            bench.part.tell(input);
            bench.part.hand_over_integral_message(text);
            bench.work_until(5'000);
            integral_c = bench.part.state().integral_c;
        });
        return integral_c;
    };
    const std::string good{ot3::control::format_integral_message({.value = 47.0F, .unix_time_s = kNowS - 60}).view()};
    CHECK(integral_with(good) == 47.0F);
    CHECK(integral_with("") != 47.0F);
    CHECK(integral_with(std::string(100, '4')) != 47.0F);
}

TEST_CASE("the kept integral comes back 10 s after the start, or 130 s if a message waits for the clock, never later") {
    constexpr float kKept = 52.5F;
    struct Result {
        std::uint32_t restored_ms = 0;
        float at_the_end = 0.0F;
    };
    const auto start_with = [&](bool with_message) {
        ot3::app::KeptIntegral::write(kKept);
        Result result;
        BoilerBench::run({}, [&](BoilerBench& bench) {
            bench.part.start_keeping_integral(ot3::control::RestartCause::Software);
            BoilerInput input = orders_to_heat();
            input.unix_time_s = 9;  // no clock
            bench.part.tell(input);
            bench.work_until(9'000);
            if (with_message) {
                bench.part.hand_over_integral_message(
                    ot3::control::format_integral_message({.value = 47.0F, .unix_time_s = 1'770'000'000}).view());
            }
            while (bench.now_ms < 200'000 && bench.part.state().integral_c != kKept) {
                bench.work_until(bench.now_ms + 1);
            }
            result.restored_ms = bench.now_ms;
            bench.part.set_integral({.value = 41.0F, .owner = ot3::control::IntegralOwner::Pid});
            input.unix_time_s = 1'770'000'060;  // the clock comes, and the network with an old message
            bench.part.tell(input);
            bench.part.hand_over_integral_message("47.0000;1770000000");
            bench.work_until(bench.now_ms + 600'000);
            result.at_the_end = bench.part.state().integral_c;
        });
        return result;
    };
    const Result without_message = start_with(false);
    CHECK(without_message.restored_ms >= 10'000);
    CHECK(without_message.restored_ms <= 11'000);
    CHECK(without_message.at_the_end == 41.0F);
    const Result waiting = start_with(true);
    CHECK(waiting.restored_ms >= 129'000);
    CHECK(waiting.restored_ms <= 131'000);
    CHECK(waiting.at_the_end == 41.0F);
}

TEST_CASE("an integral that the user sets before the kept one is back ends the restoring (spec 01, 4.12)") {
    constexpr float kSet = 41.0F;
    ot3::app::KeptIntegral::write(52.5F);
    BoilerBench::run({}, [&](BoilerBench& bench) {
        bench.part.start_keeping_integral(ot3::control::RestartCause::Software);
        bench.part.tell(orders_to_heat());
        bench.work_until(5'000);
        CHECK(bench.part.state().integral_c != kSet);
        bench.part.set_integral({.value = kSet, .owner = ot3::control::IntegralOwner::Pid});
        bench.part.tell(orders_to_heat());
        bench.work_until(8'000);
        CHECK(bench.part.state().integral_c == kSet);
        bench.work_until(60'000);  // the kept one would come back at 10 s
        CHECK(bench.part.state().integral_c == kSet);
    });
}

TEST_CASE("hot water on demand is refused where it would do nothing: boiler lost, or it takes no temperature for it") {
    constexpr std::uint32_t kMinuteMs = 60'000;
    for (const bool may_be_set : {true, false}) {
        BoilerBench::run({}, [&](BoilerBench& bench) {
            constexpr std::uint8_t kRemoteSettings = 6;
            bench.values[kRemoteSettings] = may_be_set ? 0x0101 : 0x0000;
            bench.part.tell(orders_to_heat());
            bench.work_until(2 * kMinuteMs);
            CHECK_FALSE(bench.part.state().hot_water_boost);
            CHECK(bench.part.boost_hot_water(bench.now_ms) == may_be_set);
            bench.part.tell(orders_to_heat());
            bench.work_until(3 * kMinuteMs);
            CHECK(bench.part.state().hot_water_boost == may_be_set);
            constexpr std::uint32_t kHourMs = 3'600'000;
            CHECK_FALSE(bench.part.boost_hot_water(bench.now_ms + kHourMs));  // silent since then
        });
    }
}

TEST_CASE("only an integral of our own layout is believed after a restart, not what another version has left") {
    using ot3::app::KeptIntegral;
    KeptIntegral::write(52.5F);
    CHECK(KeptIntegral::read() == 52.5F);
    const KeptIntegral::Memory good = KeptIntegral::memory();
    KeptIntegral::memory().value ^= 1U;
    CHECK(KeptIntegral::read() == 0.0F);
    KeptIntegral::memory() = good;
    KeptIntegral::memory().mark += 1;
    CHECK(KeptIntegral::read() == 0.0F);
    KeptIntegral::memory() = good;
    CHECK(KeptIntegral::read() == 52.5F);
    KeptIntegral::memory() = {.value = good.value, .mark = good.value, .seal = good.value};
    CHECK(KeptIntegral::read() == 0.0F);
    for (const std::uint32_t rubbish : {0U, 1U, 0x80U, 0x42000000U, 0xFFFFFFFFU, good.value, good.mark, good.seal}) {
        CAPTURE(rubbish);
        for (std::uint32_t KeptIntegral::Memory::* const field :
             {&KeptIntegral::Memory::value, &KeptIntegral::Memory::mark, &KeptIntegral::Memory::seal}) {
            KeptIntegral::memory() = good;
            KeptIntegral::memory().*field = rubbish;
            const bool is_changed = rubbish != good.*field;
            CHECK(KeptIntegral::read() == (is_changed ? 0.0F : 52.5F));
        }
        KeptIntegral::memory() = {.value = rubbish, .mark = rubbish, .seal = rubbish};
        CHECK(KeptIntegral::read() == 0.0F);
    }
}
