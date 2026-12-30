// What page, screen and MQTT say while the boiler does not answer (spec 02, 4.12).
#include <doctest/doctest.h>

#include <cstdint>
#include <functional>
#include <memory>

#include "cases/unit_bench.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "ot3/board/time.h"
#include "ot3/mqtt_live.h"
#include "ot3/network/readings.h"
#include "sim/board.h"
#include "sim/kernel.h"
#include "sim/trace.h"

namespace {

using ot3::device_test::UnitBench;
using ot3::link::Connection;
using ot3::network::MainLoop;
using ot3::screen::BoilerLink;

void in_a_task(const std::function<void()>& body) {
    constexpr std::uint32_t kLongEnoughMs = 70'000;
    ot3::sim::Trace trace;
    ot3::sim::Kernel kernel(trace);
    const ot3::sim::Board board(kernel);
    bool finished = false;
    kernel.start_main([&] {
        body();
        finished = true;
        kernel.end_task();
    });
    kernel.run_until(kLongEnoughMs);
    CHECK(finished);
}

void wait_until(std::uint32_t time_ms) {
    vTaskDelay(pdMS_TO_TICKS(time_ms - ot3::board::now_ms()));
    REQUIRE(ot3::board::now_ms() == time_ms);
}

struct Shown {
    bool page_lost = false;
    bool mqtt_lost = false;
    Connection page_state = Connection::None;  ///< `otStatus`
    BoilerLink screen = BoilerLink::Lost;
    bool operator==(const Shown&) const = default;
};

Shown shown(UnitBench& bench) {
    ot3::network::Readings page;
    ot3::mqtt::LiveValues broker;
    CHECK(bench.unit().in_main_loop([&](MainLoop& main) {
        main.read(page);
        main.read(broker);
    }));
    ot3::screen::View view;
    show_boiler(view, bench.values, bench.boiler.state(), ot3::board::now_ms());
    return {.page_lost = page.boiler.is_lost,
            .mqtt_lost = broker.boiler_lost,
            .page_state = page.boiler.connection,
            .screen = view.boiler.link};
}

constexpr Shown kWaiting{
    .page_lost = false, .mqtt_lost = false, .page_state = Connection::None, .screen = BoilerLink::Silent};
constexpr Shown kLost{.page_lost = true, .mqtt_lost = true, .page_state = Connection::None, .screen = BoilerLink::Lost};
constexpr Shown kAnswering{
    .page_lost = false, .mqtt_lost = false, .page_state = Connection::Ok, .screen = BoilerLink::Answering};

}  // namespace

TEST_CASE("a boiler that has never answered is lost a minute after the start, for page, screen and MQTT together") {
    for (const bool task_runs : {true, false}) {
        CAPTURE(task_runs);
        in_a_task([task_runs] {
            const auto bench = std::make_unique<UnitBench>();
            bench->start();
            CHECK(shown(*bench) == kWaiting);
            bench->boiler.start(ot3::board::now_ms(), {});
            const auto at = [&](std::uint32_t time_ms) {
                wait_until(time_ms);
                if (task_runs) {
                    static_cast<void>(bench->main_loop_and_boiler(time_ms));
                }
                return shown(*bench);
            };
            CHECK(at(59'000) == kWaiting);
            CHECK(bench->boiler.start_calibration(59'000));
            bench->boiler.cancel_calibration();
            CHECK(bench->boiler.boost_hot_water(59'000));
            CHECK(at(61'000) == kLost);
            CHECK_FALSE(bench->boiler.start_calibration(61'000));
        });
    }
}

TEST_CASE("the state of the connection shows a single late answer, which is no loss") {
    in_a_task([] {
        constexpr std::uint32_t kAnswerMs = 2'000;
        constexpr std::uint32_t kInTimeMs = 1'149;
        const auto bench = std::make_unique<UnitBench>();
        bench->start();
        bench->boiler.start(ot3::board::now_ms(), {});
        wait_until(kAnswerMs - 100);
        CHECK(bench->main_loop_and_boiler(kAnswerMs - 100).send);
        wait_until(kAnswerMs);
        bench->boiler.take_answer(kAnswerMs, {.word = 0x40192D00U, .status = ot3::link::answer_status::kSuccess});
        static_cast<void>(bench->main_loop_and_boiler(kAnswerMs));
        CHECK(shown(*bench) == kAnswering);
        wait_until(kAnswerMs + kInTimeMs);
        CHECK(shown(*bench) == kAnswering);
        wait_until(kAnswerMs + kInTimeMs + 1);
        CHECK(shown(*bench) == kWaiting);
    });
}

TEST_CASE("the screen does not say that water or rooms are heated when the boiler that did so is lost, as the page") {
    ot3::app::BoilerState boiler;
    boiler.model.dhw_active = true;
    boiler.model.ch_active = true;
    boiler.model.flame = true;
    boiler.presence.emplace(0U, true);
    ot3::settings::Settings settings;
    REQUIRE(settings.set(ot3::settings::Id::DhwMode, "water"));
    REQUIRE(settings.set(ot3::settings::Id::ChMode, "heat"));
    ot3::screen::View view;
    show_boiler(view, settings, boiler, 60'000);
    CHECK(view.water.is_heating);
    CHECK(view.boiler.activity == "heating");
    show_boiler(view, settings, boiler, 60'001);
    CHECK_FALSE(view.water.is_heating);
    CHECK(view.boiler.activity.empty());
}
