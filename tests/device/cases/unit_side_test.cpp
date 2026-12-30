// What the network asks of the application goes through the main loop.
#include "unit_side.h"

#include <doctest/doctest.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <cmath>
#include <ctime>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "cases/unit_bench.h"
#include "job_desk.h"
#include "ot3/board/time.h"
#include "sim/board.h"
#include "sim/kernel.h"
#include "sim/trace.h"
#include "time_service.h"
#include "update_part.h"

namespace {

using ot3::app::JobDesk;
using ot3::board::now_ms;
using ot3::board::wait_ms;
using ot3::sim::Kernel;

constexpr std::uint32_t kPassMs = 50;

/// A main loop that comes to its desk every 50 ms, and other tasks.
struct Rig {
    ot3::sim::Trace trace;
    Kernel kernel{trace};
    JobDesk desk;

    void start_main(std::uint32_t stands_still_ms = 0) {
        kernel.start_main([this, stands_still_ms] {
            desk.open();
            wait_ms(stands_still_ms);
            while (true) {
                desk.work();
                wait_ms(kPassMs);
            }
        });
    }
    bool ask(const std::function<void()>& job) {
        return desk.have_done([](void* pointer) { (*static_cast<const std::function<void()>*>(pointer))(); },
                              const_cast<std::function<void()>*>(&job));
    }
};

}  // namespace

TEST_CASE("a job runs in the main loop while its task waits, one per pass") {
    Rig rig;
    std::vector<std::string> done_by;
    std::vector<std::uint32_t> ended_ms;
    rig.start_main();
    for (int i = 0; i < 3; ++i) {
        rig.kernel.create_task("httpd", 5, [&] {
            wait_ms(120);
            CHECK(rig.ask([&] { done_by.push_back(rig.kernel.running()->name); }));
            ended_ms.push_back(now_ms());
            rig.kernel.end_task();
        });
    }
    rig.kernel.run_until(1'000);
    CHECK(done_by == std::vector<std::string>{"main", "main", "main"});
    CHECK(ended_ms == std::vector<std::uint32_t>{150, 200, 250});
}

TEST_CASE("a job that the main loop has no time for is withdrawn after 10 s and never runs") {
    Rig rig;
    int runs = 0;
    std::vector<std::uint32_t> ended_ms;
    rig.start_main(12'000);
    rig.kernel.create_task("httpd", 5, [&] {
        CHECK_FALSE(rig.ask([&] { ++runs; }));
        ended_ms.push_back(now_ms());
        wait_ms(5'000);
        CHECK(rig.ask([&] { runs += 10; }));  // the desk still works afterwards
        rig.kernel.end_task();
    });
    rig.kernel.run_until(20'000);
    CHECK(ended_ms == std::vector<std::uint32_t>{10'000});
    CHECK(runs == 10);
}

TEST_CASE("a job of the main loop itself runs at once") {
    Rig rig;
    bool done = false;
    rig.kernel.start_main([&] {
        rig.desk.open();
        CHECK(rig.ask([&] { done = true; }));
        CHECK(now_ms() == 0);
        rig.kernel.end_task();
    });
    rig.kernel.run_until(100);
    CHECK(done);
}

namespace {

void read_and_set_integral() {
    using ot3::network::Readings;
    const auto bench = std::make_unique<ot3::device_test::UnitBench>();
    ot3::settings::Settings& values = bench->values;
    ot3::app::PlanPart& plan = bench->plan;
    ot3::app::BoilerPart& boiler = bench->boiler;
    ot3::network::Unit& unit = bench->unit();
    bench->start();
    const auto takes_integral = [&](float value) {
        bool was_taken = false;
        CHECK(unit.in_main_loop([&](ot3::network::MainLoop& main) { was_taken = main.set_integral(value); }));
        return was_taken;
    };
    const auto read = [&] {
        Readings readings;
        CHECK(unit.in_main_loop([&](ot3::network::MainLoop& main) { main.read(readings); }));
        return readings;
    };
    // Date and time, so that the page counts by the clock of the house and not by that of the phone (B95)
    std::tm local_time{};
    const std::string shown(read().local_time);
    const char* const rest = strptime(shown.c_str(), "%Y-%m-%d %H:%M:%S", &local_time);
    CHECK(rest == shown.c_str() + std::string_view("2026-01-14 18:20:05").size());
    CHECK_FALSE(read().boiler.is_lost);  // it has a minute to show up
    CHECK(read().memory.free_bytes > read().memory.lowest_free_bytes);
    boiler.start(0, {});
    const auto main_loop_and_boiler = [&](std::uint32_t now_ms) { return bench->main_loop_and_boiler(now_ms); };
    CHECK(main_loop_and_boiler(500).send);
    boiler.take_answer(600, {.word = 0x40192D00U, .status = ot3::link::answer_status::kSuccess});  // flow 45.0
    CHECK(takes_integral(33.0F));
    static_cast<void>(main_loop_and_boiler(1'000));
    CHECK_FALSE(read().boiler.is_lost);
    CHECK(read().boiler.model.flow_c.value == 45.0F);
    CHECK(read().integral == 33.0F);
    for (const float not_taken : {-3.0F, 9.0F, 81.0F, NAN}) {
        CHECK_FALSE(takes_integral(not_taken));
    }
    static_cast<void>(main_loop_and_boiler(1'500));
    CHECK(read().integral == 33.0F);
    CHECK(takes_integral(12.0F));  // not the trim of Hybrid
    static_cast<void>(main_loop_and_boiler(2'000));
    CHECK(read().integral < 33.0F);

    // A CH max of the same request counts already, a higher one as well as a lower one
    values.set<ot3::settings::Id::ChLimit>(45.0F);
    static_cast<void>(main_loop_and_boiler(2'100));
    values.set<ot3::settings::Id::ChLimit>(70.0F);
    CHECK(takes_integral(60.0F));
    static_cast<void>(main_loop_and_boiler(2'200));
    CHECK(read().integral == 60.0F);
    values.set<ot3::settings::Id::ChLimit>(45.0F);
    CHECK_FALSE(takes_integral(50.0F));
    static_cast<void>(main_loop_and_boiler(2'300));
    CHECK(read().integral == 45.0F);  // the old one, within the new limit

    // The PID floor of the same request too: a value below it would be raised to it
    values.set<ot3::settings::Id::PidFloor>(40.0F);
    CHECK_FALSE(takes_integral(39.0F));
    CHECK(takes_integral(41.0F));
    static_cast<void>(main_loop_and_boiler(2'400));
    CHECK(read().integral == 41.0F);

    const float before = read().integral;
    values.set<ot3::settings::Id::HeatingAlgo>(static_cast<std::uint8_t>(ot3::control::Algorithm::Hybrid));
    for (const float not_taken : {40.0F, 10.0F, -8.5F}) {  // the trim reaches as far as `trimAuth`, here 8
        CHECK_FALSE(takes_integral(not_taken));
    }
    CHECK(takes_integral(-8.0F));
    static_cast<void>(main_loop_and_boiler(2'500));
    CHECK(read().integral == before);

    // Boost, away and vacation, and a setpoint of the user, which ends them (B159)
    using ot3::schedule::HoldMode;
    using ot3::settings::Refusal;
    values.set<ot3::settings::Id::RoomSp>(20.0F);
    const ot3::schedule::HoldRequest boost{.mode = HoldMode::Boost, .temperature_c = 23.0F, .minutes = 60};
    Refusal refusal = Refusal::NoHold;
    CHECK(unit.in_main_loop([&](ot3::network::MainLoop& main) { refusal = main.hold(boost); }));
    CHECK(refusal == Refusal::None);
    CHECK(read().hold.mode == HoldMode::Boost);
    CHECK(read().hold.temperature_c == 23.0F);
    CHECK(values.get<ot3::settings::Id::RoomSp>() == 23.0F);
    CHECK(unit.in_main_loop([](ot3::network::MainLoop& main) { main.set_room_setpoint(21.0F); }));
    plan.pass({.now_ms = 1'000,
               .unix_s = ot3::app::TimeService::unix_time_s(),
               .room_c = 20.0F,
               .room_known = true,
               .on_fallback = false,
               .is_corrected = false,
               .outside_c = NAN});
    CHECK(read().hold.mode == HoldMode::Off);
    CHECK(values.get<ot3::settings::Id::RoomSp>() == 21.0F);

    // Actions of Hybrid
    using ot3::network::HybridAction;
    const auto acts = [&](HybridAction action) {
        bool has_acted = false;
        CHECK(unit.in_main_loop([&](ot3::network::MainLoop& main) { has_acted = main.act_on_hybrid(action); }));
        return has_acted;
    };
    CHECK_FALSE(read().hybrid.hot_water_boost);
    CHECK(values.set(ot3::settings::Id::DhwMode, std::string_view("off")));
    CHECK_FALSE(acts(HybridAction::HeatWater));
    static_cast<void>(main_loop_and_boiler(2'900));
    CHECK_FALSE(read().hybrid.hot_water_boost);
    CHECK(values.set(ot3::settings::Id::DhwMode, std::string_view("water")));
    CHECK(acts(HybridAction::HeatWater));
    static_cast<void>(main_loop_and_boiler(3'000));
    CHECK(read().hybrid.hot_water_boost);
    values.set<ot3::settings::Id::LearnFad>(55.0F);
    values.set<ot3::settings::Id::LearnM0>(55.0F);
    CHECK(acts(HybridAction::ForgetLearned));
    CHECK(values.get<ot3::settings::Id::LearnFad>() == 0.0F);
    CHECK(values.get<ot3::settings::Id::LearnM0>() == 30.0F);
    CHECK(acts(HybridAction::Calibrate));
    static_cast<void>(main_loop_and_boiler(6'000));
    CHECK(read().hybrid.calibrating);
    CHECK_FALSE(acts(HybridAction::Calibrate));  // it runs already
    CHECK(acts(HybridAction::Cancel));
    static_cast<void>(main_loop_and_boiler(9'000));
    CHECK_FALSE(read().hybrid.calibrating);
    CHECK(read().hybrid.modulation_limit_works);
    CHECK(read().hybrid.abilities != nullptr);
}

}  // namespace

TEST_CASE("the web page reads the values of boiler, control and memory, and sets the integral") {
    Rig rig;
    const ot3::sim::Board board(rig.kernel);
    bool done = false;
    rig.kernel.start_main([&] {
        read_and_set_integral();
        done = true;
        rig.kernel.end_task();
    });
    rig.kernel.run_until(1'000);
    CHECK(done);
}

TEST_CASE("the page is told that the room target is not stored while the storage refuses its hold") {
    using ot3::schedule::HoldMode;
    using ot3::sim::FlashFault;
    for (const FlashFault fault : {FlashFault::None, FlashFault::Write}) {
        CAPTURE(static_cast<int>(fault));
        Rig rig;
        ot3::sim::Board board(rig.kernel);
        board.break_flash(fault);
        bool done = false;
        rig.kernel.start_main([&] {
            const auto bench = std::make_unique<ot3::device_test::UnitBench>();
            bench->settings.start_flash();
            bench->settings.load();
            bench->start();
            const ot3::schedule::HoldRequest away{.mode = HoldMode::Away, .temperature_c = {}, .minutes = 0};
            CHECK(bench->plan.request(away) == ot3::settings::Refusal::None);
            ot3::network::Readings readings;
            CHECK(bench->unit().in_main_loop([&](ot3::network::MainLoop& main) { main.read(readings); }));
            CHECK(readings.hold.mode == HoldMode::Away);
            CHECK(readings.not_stored[ot3::settings::index_of(ot3::settings::Id::RoomSp)] ==
                  (fault == FlashFault::Write));
            done = true;
            rig.kernel.end_task();
        });
        rig.kernel.run_until(1'000);
        CHECK(done);
    }
}
