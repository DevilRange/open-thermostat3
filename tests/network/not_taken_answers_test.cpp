#include <doctest/doctest.h>

#include <string_view>

#include "settings_original.h"
#include "web_bench.h"

/// B157: "OK" alone means that nothing was left out (decision 53).
namespace {

using ot3::network::Answer;
using ot3::network::WebDeviations;
using ot3::settings::Id;
using ot3::settings::SettingsDeviations;
using ot3::test::WebBench;

/// All corrections, but the answers stay silent as those of the original.
WebDeviations silent() {
    WebDeviations fixes;
    fixes.settings = ot3::test::all_but(&SettingsDeviations::left_out_told);
    return fixes;
}

void check(const Answer& answer, int status, std::string_view text) {
    CHECK(answer.status == status);
    CHECK(answer.text == text);
}

TEST_CASE("/save-config names what it left out and saves the rest") {
    WebBench bench;
    check(bench.post("/save-config", R"({"pidKp":12,"chMin":"35"})"), 400,
          "Not taken: chMin. Everything else in the request is saved");
    CHECK(bench.unit.values.get<Id::PidKp>() == 12.0F);
    check(bench.post("/save-config", R"({"chMin":"35","webAuthEn":true})"), 400,
          "Not taken: chMin, webAuthEn. Everything else in the request is saved");
    check(bench.post("/save-config",
                     R"({"pidKp":[],"pidKi":[],"chMin":[],"chMax":[],"applType":[],"emitExp":[],"trimAuth":[]})"),
          400,
          "Not taken: pidKp, pidKi, applType, emitExp, trimAuth and 2 more. Everything else in the request is saved");
    check(bench.post("/save-config", R"({"pidKp":null,"chMin":unavailable,"noSuchField":5,"mqttPassword":""})"), 200,
          "OK");
    WebBench as_before(silent());
    check(as_before.post("/save-config", R"({"pidKp":12,"chMin":"35"})"), 200, "OK");
}

TEST_CASE("/save-schedule and /save-sensor-config") {
    WebBench bench;
    check(bench.post("/save-schedule", R"({"skd":{"mo":[]},"skd_en":1,"tz_id":"1","tz":"UTC0"})"), 400,
          "Not taken: tz_id, tz, skd_en. Everything else in the request is saved");
    CHECK(bench.unit.values.get<Id::Schedule>() == R"({"mo":[]})");
    check(bench.post("/save-schedule", R"({"skd_en":true})"), 200, "OK");
    check(bench.post("/save-sensor-config", R"({"mode":"mqtt"})"), 400,
          "mode should be BuiltIn, MQTT, Bluetooth or External");
    WebBench as_before(silent());
    check(as_before.post("/save-schedule", R"({"skd_en":1})"), 200, "OK");
    check(as_before.post("/save-sensor-config", R"({"mode":"mqtt"})"), 200, "OK");
}

TEST_CASE("/api/set: a good value that is not used is no error, but the text says so") {
    WebBench bench;
    auto& sensors = bench.unit.sensor_pass();
    sensors.pushed_room().enable(true);
    const auto set = [&bench](std::string_view body) { return bench.post("/api/set", body); };
    check(set(R"({"roomTemp":21,"outsideTemp":5})"), 200, "OK, but not used: outsideTemp (another source is chosen)");
    CHECK(sensors.pushed_room().reading(bench.unit.pass_ms).value_c == 21.0F);
    check(set(R"({"roomTemp":31.5,"outsideTemp":5})"), 200,
          "OK, but not used: roomTemp (more than 10 K from the last value; the next one counts), "
          "outsideTemp (another source is chosen)");
    check(set(R"({"roomTemp":31.5})"), 200, "OK");
}

TEST_CASE("/api/set: a value that no sensor can have is an error, whatever source is chosen") {
    WebBench bench;
    check(bench.post("/api/set", R"({"roomTemp":-127})"), 400, "roomTemp is outside -40 to 85 \u00b0C");
    check(bench.post("/api/set", R"({"roomTemp":21,"outsideTemp":200})"), 400,
          "outsideTemp is outside -40 to 85 \u00b0C");
    check(bench.post("/api/set", R"({"ierr":"x","outsideTemp":200})"), 400, "ierr is not a valid number");
    WebBench as_before(silent());
    check(as_before.post("/api/set", R"({"roomTemp":-127,"outsideTemp":5})"), 200, "OK");
}

}  // namespace
