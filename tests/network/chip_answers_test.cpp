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
