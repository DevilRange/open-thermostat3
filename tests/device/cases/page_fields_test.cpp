// Fields of the page that the original does not have or fills in another way, from their source to the answer: the next
// point of the weekly schedule in /system-status, the floor of the PID in use in /config-thermostat-state (F10) and the
// exhaust temperature (F02).
#include <doctest/doctest.h>

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

#include "cases/boiler_bench.h"
#include "cases/page_bench.h"
#include "ot3/ot_data_id.h"
#include "settings_mapping.h"
#include "state_answers.h"
#include "time_service.h"

namespace {

using ot3::device_test::BoilerBench;
using ot3::device_test::PageBench;
using ot3::settings::Id;

bool has(const std::string& answer, std::string_view text) {
    return answer.find(text) != std::string::npos;
}

/// The same time every day, so that the day of the test does not matter.
std::string every_day_at_half_past_six(std::string_view value) {
    std::string text = "{";
    for (const char* day : {"mo", "tu", "we", "th", "fr", "sa", "su"}) {
        text += std::string(text.size() > 1 ? "," : "") + "\"" + day + R"(":[{"t":"06:30","v":)" + std::string(value) +
                "}]";
    }
    return text + "}";
}

constexpr std::string_view kNoPoint = R"("nextPointTime":null,"nextPointSetpoint":null)";

}  // namespace

TEST_CASE("the page learns the next point of the schedule in local time, within the limits of the room setpoint") {
    BoilerBench::run({}, [](BoilerBench& bench) {
        const auto page = std::make_unique<PageBench>(bench.part);
        // The schedule reckons with the zone of the settings, the page with that of the C library.
        REQUIRE(page->values.set(Id::Tz, "JST-9"));  // not the zone from before, which would change nothing
        ot3::app::TimeService().change(ot3::app::time_settings(page->values));
        const auto status = [&page] { return page->page(ot3::network::write_system_status); };
        page->values.set<Id::ScheduleEn>(false);
        CHECK(has(status(), kNoPoint));
        REQUIRE(page->values.set(Id::Schedule, every_day_at_half_past_six("21.5")));
        CHECK(has(status(), kNoPoint));
        page->values.set<Id::ScheduleEn>(true);
        CHECK(has(status(), R"(06:30:00","nextPointSetpoint":21.5)"));  // at once, not only in the next minute
        page->values.set<Id::RoomSpMax>(20.0F);
        CHECK(has(status(), R"(06:30:00","nextPointSetpoint":20)"));
        REQUIRE(page->values.set(Id::Schedule, "{}"));
        CHECK(has(status(), kNoPoint));
    });
}

TEST_CASE("the page learns the floor of the PID that is in use, once the control has run") {
    BoilerBench::run({}, [](BoilerBench& bench) {
        const auto page = std::make_unique<PageBench>(bench.part);
        const auto state = [&page] { return page->page(ot3::network::write_thermostat_state); };
        page->values.set<Id::PidFloor>(50.0F);
        CHECK(has(state(), R"("pidFloorInUse":null)"));
        bench.values[ot3::link::data_id::kChBounds] = 0x2D14;  // 20 to 45 degrees
        ot3::app::BoilerInput input;
        input.orders.revision = 1;
        bench.part.tell(input);
        bench.work_until(60'000);
        CHECK(has(state(), R"("pidFloorInUse":40)"));  // 5 K below the most that the boiler takes
        page->values.set<Id::PidFloor>(38.0F);
        CHECK(has(state(), R"("pidFloorInUse":38)"));
        page->values.set<Id::PidFloor>(0.0F);
        CHECK(has(state(), R"("pidFloorInUse":0)"));
    });
}

TEST_CASE("the exhaust temperature of a boiler with the other number format, from the switch to the page (F02)") {
    constexpr std::uint32_t kEndMs = 300'000;
    for (const bool is_on : {false, true}) {
        CAPTURE(is_on);
        const auto body = [&](BoilerBench& bench) {
            const auto page = std::make_unique<PageBench>(bench.part);
            const auto status = [&] {
                bench.catch_up();  // the page looks at the clock: a boiler that is lost has no value
                return page->page(ot3::network::write_system_status);
            };
            page->values.set<Id::ExhaustOther>(is_on);
            bench.values[ot3::link::data_id::kExhaustTemperature] = 0x2D00;  // 45 degrees, 8 bits behind the point
            ot3::app::BoilerInput input;
            input.orders.revision = 1;
            input.orders.boiler = ot3::app::control_settings(page->values).boiler;
            bench.part.tell(input);
            bench.work_until(2'000);
            CHECK(has(status(), R"("exhaustTemperature":null)"));
            CHECK_FALSE(has(status(), "exhaustNeedsSwitch"));
            bench.work_until(kEndMs);  // the boiler is asked for it about once a minute
            CHECK(has(status(), is_on ? R"("exhaustTemperature":45)" : R"("exhaustTemperature":11520)"));
            CHECK(has(status(), R"("exhaustNeedsSwitch":true)") != is_on);
        };
        BoilerBench::run({}, body, kEndMs + 1'000);
    }
}
