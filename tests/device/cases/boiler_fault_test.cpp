// The fault bit of the boiler, from its answer to page and screen (spec 02, 4.4 and 4.12; spec 03c, 4.3).
#include <doctest/doctest.h>

#include <algorithm>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

#include "cases/boiler_bench.h"
#include "cases/page_bench.h"
#include "ot3/ot_data_id.h"
#include "screen_part.h"
#include "state_answers.h"

namespace {

using ot3::device_test::BoilerBench;
using ot3::device_test::PageBench;
using ot3::screen::BoilerLink;

constexpr std::uint16_t kNoFault = 0x0000;
constexpr std::uint16_t kFault = 0x0001;

/// One pass of the OpenTherm task. True if it has asked for the state of the boiler.
bool asks_for_state(BoilerBench& bench) {
    return std::ranges::any_of(bench.work_until(bench.now_ms + 1),
                               [](std::uint32_t word) { return ((word >> 16U) & 0xFFU) == 0; });
}

/// The page is asked here and now, both of its answers with the state of the connection.
void check_shown(const BoilerBench& bench, PageBench& page, std::string_view connection, bool has_error) {
    CAPTURE(connection);
    bench.catch_up();
    const std::string wanted = "\"otStatus\":\"" + std::string(connection) + "\"";
    const std::string status = page.page(ot3::network::write_system_status);
    CHECK(status.find(wanted) != std::string::npos);
    CHECK(page.page(ot3::network::write_system_data).find(wanted) != std::string::npos);
    CHECK((status.find(R"("uiError":"Boilererror0")") != std::string::npos) == has_error);
}

ot3::screen::BoilerView on_screen(const BoilerBench& bench, const PageBench& page) {
    ot3::screen::View view;
    show_boiler(view, page.values, bench.part.state(), bench.now_ms);
    return view.boiler;
}

}  // namespace

TEST_CASE(
    "a fault of the boiler is a state of its own for the connection, on both answers for the page and the screen") {
    constexpr std::uint32_t kLongEnoughMs = 60'000;
    BoilerBench::run(
        {},
        [](BoilerBench& bench) {
            const auto page = std::make_unique<PageBench>(bench.part);
            const auto screen = [&] { return on_screen(bench, *page); };
            ot3::app::BoilerInput input;
            input.orders.revision = 1;
            bench.part.tell(input);
            bench.values[ot3::link::data_id::kStatus] = kNoFault;
            bench.work_until(10'000);
            check_shown(bench, *page, "OK", false);
            CHECK(screen().link == BoilerLink::Answering);
            CHECK_FALSE(screen().fault);

            bench.values[ot3::link::data_id::kStatus] = kFault;
            for (int answers = 0; answers < 2;) {  // only the second equal one counts
                check_shown(bench, *page, "OK", false);
                answers += asks_for_state(bench) ? 1 : 0;
            }
            static_cast<void>(asks_for_state(bench));
            check_shown(bench, *page, "Fault", true);
            CHECK(screen().link == BoilerLink::Answering);  // the symbol is out because of the fault
            CHECK(screen().fault);

            bench.is_silent = true;
            bench.work_until(bench.now_ms + 3'000);
            check_shown(bench, *page, "Noconnection", true);  // the white space is taken out
            CHECK(screen().link == BoilerLink::Silent);

            bench.is_silent = false;
            bench.values[ot3::link::data_id::kStatus] = kNoFault;
            bench.work_until(bench.now_ms + 10'000);
            check_shown(bench, *page, "OK", false);
            CHECK_FALSE(screen().fault);
        },
        kLongEnoughMs);
}
