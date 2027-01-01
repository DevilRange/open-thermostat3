// What the STM32 says about itself, in the answers for the page System (docs/features/F15, part A).
#include <doctest/doctest.h>

#include <string>
#include <string_view>

#include "vectors.h"
#include "web_bench.h"

namespace {

using ot3::json::Value;
using ot3::test::WebBench;

Value field(WebBench& bench, std::string_view path, const std::string& name) {
    return ot3::json::parse(bench.get(path).text)[name];
}

}  // namespace

TEST_CASE("/system-status: what the STM32 says about itself, null without an answer (F15)") {
    WebBench bench;
    for (const char* const name : {"chipProgram", "chipBoard", "chipCpu", "chipUptimeRaw"}) {
        CAPTURE(name);
        CHECK(bench.get("/system-status").text.find(std::string("\"") + name + "\": null") != std::string_view::npos);
    }
    bench.unit.readings.chip = {
        .cpu_version = 1, .program_version = 2, .board_revision = 3, .raw_uptime = 4'294'967'295};
    CHECK(field(bench, "/system-status", "chipCpu").number() == 1);
    CHECK(field(bench, "/system-status", "chipProgram").number() == 2);
    CHECK(field(bench, "/system-data", "chipBoard").number() == 3);
    CHECK(field(bench, "/system-data", "chipUptimeRaw").number() == 4'294'967'295);
}

TEST_CASE("/system-status and /system-data: a silent STM32 and its restarts, whatever otStatus says (F13)") {
    WebBench bench;
    for (const char* const path : {"/system-status", "/system-data"}) {
        CAPTURE(path);
        bench.unit.readings.chip_restarts = {};
        const std::string_view healthy = bench.get(path).text;
        CHECK(healthy.find(R"("chipSilent": false)") != std::string_view::npos);
        CHECK(healthy.find(R"("chipRestarts": 0)") != std::string_view::npos);
        CHECK(healthy.find(R"("chipRestartedAgo": null)") != std::string_view::npos);
        const std::string before = field(bench, path, "otStatus").text();
        bench.unit.readings.chip_restarts = {.is_silent = true, .count = 3, .last_s_ago = 75};
        CHECK(bench.get(path).text.find(R"("chipSilent": true)") != std::string_view::npos);
        CHECK(field(bench, path, "chipRestarts").number() == 3);
        CHECK(field(bench, path, "chipRestartedAgo").number() == 75);
        CHECK(field(bench, path, "otStatus").text() == before);
    }
}
