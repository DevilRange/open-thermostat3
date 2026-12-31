// What cannot be stored is told through the application: from a fault of the flash storage to the answers of the page
// (F11, B.2; B165).
#include <doctest/doctest.h>

#include <functional>
#include <string>
#include <string_view>

#include "cases/page_bench.h"
#include "sim/board.h"
#include "sim/kernel.h"
#include "sim/trace.h"
#include "state_answers.h"

namespace {

using ot3::device_test::PageBench;
using ot3::settings::Id;
using ot3::sim::FlashFault;

void run_with(FlashFault fault, const std::function<void(ot3::sim::Board&, PageBench&)>& body) {
    ot3::sim::Trace trace;
    ot3::sim::Kernel kernel(trace);
    ot3::sim::Board board(kernel);
    board.break_flash(fault);
    bool finished = false;
    kernel.start_main([&] {
        ot3::app::BoilerPart boiler;
        PageBench page(boiler);
        page.settings_part().start_flash();
        page.settings_part().load();
        body(board, page);
        finished = true;
        kernel.end_task();
    });
    kernel.run_until(60'000);
    CHECK(finished);
}

bool has(const std::string& answer, std::string_view text) {
    return answer.find(text) != std::string::npos;
}

}  // namespace

TEST_CASE("a setting that the storage refuses is named on the page until it is stored") {
    run_with(FlashFault::None, [](ot3::sim::Board& board, PageBench& page) {
        static_cast<void>(page.settings_part().take_changes());
        page.settings_part().save_now();  // the start values of the PID too
        CHECK_FALSE(has(page.page(ot3::network::write_system_status), "notSaved"));
        board.break_flash(FlashFault::Write);
        page.values.set<Id::ChMin>(41.0F);
        page.settings_part().save_now();
        CHECK(has(page.page(ot3::network::write_system_status), R"("notSaved":["chMin"])"));
        board.break_flash(FlashFault::None);
        page.settings_part().save_now();
        CHECK_FALSE(has(page.page(ot3::network::write_system_status), "notSaved"));
    });
}

TEST_CASE("a schedule that the storage refuses is named on the page, the other settings of the same save are stored") {
    run_with(FlashFault::None, [](ot3::sim::Board& board, PageBench& page) {
        static_cast<void>(page.settings_part().take_changes());
        page.settings_part().save_now();
        auto& stored = board.flash_namespace("ot-thermostat");
        stored.clear();
        board.break_flash(FlashFault::WriteText);
        page.values.set<Id::ChMin>(41.0F);
        REQUIRE(page.values.set(Id::Schedule, R"({"mo":[{"t":"06:30","v":21}]})"));
        page.settings_part().save_now();
        CHECK(has(page.page(ot3::network::write_system_status), R"("notSaved":["schedule"])"));
        CHECK(stored.contains("chMin"));
        CHECK_FALSE(stored.contains("schedule"));
        board.break_flash(FlashFault::None);
        page.settings_part().save_now();
        CHECK_FALSE(has(page.page(ot3::network::write_system_status), "notSaved"));
        CHECK(stored.contains("schedule"));
    });
}

TEST_CASE("B190: a first password that the storage refuses: its switch is not stored either, the page names both") {
    run_with(FlashFault::None, [](ot3::sim::Board& board, PageBench& page) {
        auto& stored = board.flash_namespace("ot-thermostat");
        board.break_flash(FlashFault::WriteText);
        page.values.set<Id::WebAuthEn>(true);
        REQUIRE(page.values.set(Id::WebAuthHash, std::string(96, 'a')));
        page.settings_part().save_now();
        CHECK(has(page.page(ot3::network::write_system_status), R"("notSaved":["webAuthEn","webAuthPass"])"));
        CHECK_FALSE(stored.contains("webAuthEn"));
        board.break_flash(FlashFault::None);
        page.settings_part().save_now();
        CHECK_FALSE(has(page.page(ot3::network::write_system_status), "notSaved"));
        CHECK(stored.contains("webAuthEn"));
        CHECK(stored.contains("webAuthHash"));
    });
}

TEST_CASE("B191: a reset while the storage takes no new text: the old ones are erased") {
    run_with(FlashFault::None, [](ot3::sim::Board& board, PageBench& page) {
        auto& stored = board.flash_namespace("ot-thermostat");
        REQUIRE(page.values.set(Id::Schedule, R"({"mo":[{"t":"06:30","v":21}]})"));
        REQUIRE(page.values.set(Id::ChMode, "heat"));
        page.settings_part().save_now();
        REQUIRE(stored.contains("schedule"));
        board.break_flash(FlashFault::WriteText);
        page.settings_part().reset();
        page.settings_part().save_now();
        CHECK_FALSE(has(page.page(ot3::network::write_system_status), "notSaved"));
        CHECK_FALSE(stored.contains("schedule"));
        CHECK_FALSE(stored.contains("chMode"));
    });
}

TEST_CASE("the page learns whether the settings of ours can be stored, and resets them only then") {
    for (const FlashFault fault : {FlashFault::None, FlashFault::OwnArea}) {
        const bool works = fault == FlashFault::None;
        CAPTURE(works);
        run_with(fault, [&](ot3::sim::Board& /*board*/, PageBench& page) {
            CHECK(has(page.page(ot3::network::write_config_state), R"("extraSettings":"FAILED")") == !works);
            page.values.set<Id::BoostMinutes>(90);
            CHECK(page.answer_own_settings(false) == works);
            CHECK(page.values.get<Id::BoostMinutes>() == 90);
            CHECK(page.answer_own_settings(true) == works);
            CHECK(page.values.get<Id::BoostMinutes>() == (works ? 60 : 90));
        });
    }
}
