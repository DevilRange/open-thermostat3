#include "live_schedule.h"

#include <doctest/doctest.h>

#include "routes.h"
#include "settings_bench.h"
#include "web_bench.h"

namespace {

using ot3::network::LiveSchedule;
using ot3::test::WebBench;

TEST_CASE("the state goes out every 5 s, after a change and when it is asked for") {
    LiveSchedule schedule;
    std::uint32_t now_ms = 0xFFFF'F000;  // the counter wraps on the way
    CHECK(schedule.is_due(now_ms, 7));   // the first one
    now_ms += 50;
    CHECK_FALSE(schedule.is_due(now_ms, 7));
    CHECK(schedule.is_due(now_ms, 8));
    CHECK_FALSE(schedule.is_due(now_ms + 4999, 8));
    CHECK(schedule.is_due(now_ms + 5000, 8));
    now_ms += 5000;

    schedule.ask();
    schedule.ask();
    CHECK(schedule.is_due(now_ms + 50, 8));
    CHECK_FALSE(schedule.is_due(now_ms + 100, 8));
}

TEST_CASE("a message of a browser goes through the main loop") {
    WebBench bench;
    bench.message("c_mode=heat");
    bench.message("c_target=19.5");
    CHECK(bench.unit.values.get<ot3::settings::Id::RoomSp>() == 19.5F);
    bench.unit.is_busy = true;
    bench.message("c_target=20");
    CHECK(bench.unit.values.get<ot3::settings::Id::RoomSp>() == 19.5F);
}

TEST_CASE("the upload for the STM32 says what has happened") {
    using ot3::network::StmUpdate;
    CHECK(ot3::network::answer_to(StmUpdate::Installed).status == 200);
    for (const StmUpdate result : {StmUpdate::Failed, StmUpdate::Busy, StmUpdate::WrongSize}) {
        const ot3::network::Answer answer = ot3::network::answer_to(result);
        CHECK(answer.status >= 400);
        CHECK(answer.text.size() > 2);
    }
}

}  // namespace
