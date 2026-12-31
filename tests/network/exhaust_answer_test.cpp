#include <doctest/doctest.h>

#include <string>
#include <string_view>

#include "ot3/ot_exhaust.h"
#include "vectors.h"
#include "web_bench.h"

namespace {

using namespace ot3::test;
using ot3::settings::Id;

ot3::json::Value field(WebBench& bench, std::string_view path, const std::string& name) {
    return ot3::json::parse(bench.get(path).text)[name];
}

}  // namespace

TEST_CASE("/system-status: the exhaust temperature in the other number format, with the switch and without (F02)") {
    using ot3::link::ExhaustFormat;
    WebBench bench;
    ot3::network::BoilerReadings& boiler = bench.unit.readings.boiler;
    const auto exhaust = [&bench] { return field(bench, "/system-status", "exhaustTemperature"); };
    boiler.model.exhaust_c = 0x2D00;  // 45 degrees with 8 bits behind the point
    boiler.model.exhaust_is_known = true;
    CHECK(exhaust().number() == 0x2D00);  // the switch is off: as the original
    CHECK_FALSE(ot3::json::parse(bench.get("/system-status").text).has("exhaustNeedsSwitch"));
    boiler.model.exhaust_needs_switch = true;
    CHECK(field(bench, "/system-status", "exhaustNeedsSwitch").number() == 1);
    boiler.model.exhaust_needs_switch = false;
    boiler.is_lost = true;
    CHECK(exhaust().number() == 0x2D00);
    boiler.is_lost = false;
    boiler.model.exhaust_format = ExhaustFormat::Unknown;
    CHECK(exhaust().is_null());
    boiler.model.exhaust_format = ExhaustFormat::Fraction;
    CHECK(exhaust().number() == 45);
    boiler.is_lost = true;
    CHECK(exhaust().is_null());

    CHECK(field(bench, "/config-state", "exhaustOther").number() == 0);
    bench.unit.values.set<Id::ExhaustOther>(true);
    CHECK(field(bench, "/config-state", "exhaustOther").number() == 1);
}
