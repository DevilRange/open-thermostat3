// The settings that only this firmware has, and what the storage has refused (docs/features/F11, B.2; decision 53).
#include <doctest/doctest.h>

#include <string>
#include <string_view>

#include "json.h"
#include "ot3/settings_config.h"
#include "settings_original.h"
#include "web_bench.h"

namespace {

using ot3::json::Value;
using ot3::network::Answer;
using ot3::network::Method;
using ot3::settings::Id;
using ot3::settings::index_of;
using ot3::test::WebBench;

Value state(WebBench& bench, std::string_view path = "/config-state") {
    return ot3::json::parse(bench.get(path).text);
}

Answer answer_question(WebBench& bench, std::string_view body) {
    return bench.send(
        {.method = Method::Post, .path = "/extras-seen", .content_type = "application/json", .body = body});
}

TEST_CASE("the PID floor is null until somebody has chosen one") {
    WebBench bench;
    CHECK(state(bench)["pidFloor"].number() == 0);
    bench.unit.values.mark_unset(Id::PidFloor);
    CHECK(state(bench)["pidFloor"].is_null());
    bench.unit.readings.own_settings.can_be_stored = false;  // then the page must not ask
    CHECK(state(bench)["pidFloor"].number() == 0);
    bench.unit.readings.own_settings.can_be_stored = true;
    CHECK(bench.post("/save-config", R"({"pidFloor":0})").status == 200);
    CHECK(state(bench)["pidFloor"].number() == 0);
}

TEST_CASE("settings that the storage has refused are named as in /save-config") {
    WebBench bench;
    bench.unit.readings.not_stored.set(index_of(Id::ChLimit));
    bench.unit.readings.not_stored.set(index_of(Id::Schedule));
    const Value names = state(bench, "/system-status")["notSaved"];
    REQUIRE(names.size() == 2);
    CHECK((names[0].text() == "chMax" || names[1].text() == "chMax"));
    CHECK((names[0].text() == "schedule" || names[1].text() == "schedule"));

    bench.unit.readings.wifi.is_kept = false;
    CHECK(state(bench, "/system-status")["notSaved"].size() == 3);
    CHECK(state(bench, "/system-status")["notSaved"][0].text() == "wifi");
}

TEST_CASE("what acts again after a visit to the original is told until the answer") {
    WebBench bench;
    CHECK_FALSE(state(bench).has("backInUse"));
    CHECK_FALSE(state(bench).has("extraSettings"));
    bench.unit.values.set<Id::PidFloor>(37.0F);
    bench.unit.values.set<Id::SensorFallback>(true);
    bench.unit.readings.own_settings.back_in_use.set(index_of(Id::PidFloor));
    bench.unit.readings.own_settings.back_in_use.set(index_of(Id::SensorFallback));
    const Value again = state(bench)["backInUse"];
    CHECK(again.members().size() == 2);
    CHECK(again["pidFloor"].number() == 37);
    CHECK(again["sensorFallback"].number() == 1);

    bench.unit.readings.own_settings.can_be_stored = false;
    CHECK_FALSE(state(bench).has("backInUse"));
    CHECK(state(bench)["extraSettings"].text() == "FAILED");
}

TEST_CASE("the two settings of burner protection are asked about only while it is on (F05)") {
    WebBench bench;
    bench.unit.values.set<Id::BpRest>(std::uint8_t{10});
    bench.unit.values.set<Id::BpLimit>(6.0F);
    for (const Id id : {Id::BurnerProt, Id::BpRest, Id::BpLimit}) {
        bench.unit.readings.own_settings.back_in_use.set(index_of(id));
    }
    bench.unit.values.set<Id::BurnerProt>(std::uint8_t{0});
    CHECK(state(bench)["backInUse"].members().size() == 1);
    CHECK(state(bench)["backInUse"].has("burnerProt"));
    bench.unit.readings.own_settings.back_in_use.reset(index_of(Id::BurnerProt));
    CHECK_FALSE(state(bench).has("backInUse"));  // not an empty question

    bench.unit.values.set<Id::BurnerProt>(std::uint8_t{2});
    CHECK(state(bench)["backInUse"].members().size() == 2);
    CHECK(state(bench)["backInUse"]["bpRest"].number() == 10);
    CHECK(state(bench)["backInUse"]["bpLimit"].number() == 6);
}

TEST_CASE("/extras-seen: keep or reset") {
    for (const std::string_view body : {"{}", R"({"reset":null})", R"({"reset":false})"}) {
        CAPTURE(body);
        WebBench bench;
        CHECK(answer_question(bench, body).status == 200);
        CHECK(bench.unit.own_settings_reset == false);
    }
    WebBench bench;
    CHECK(answer_question(bench, R"({"reset":true})").status == 200);
    CHECK(bench.unit.own_settings_reset == true);
}

TEST_CASE("/extras-seen: what cannot be read or done is refused, and nothing happens") {
    for (const std::string_view body : {R"({"reset":"yes"})", R"({"reset":1})", R"({"reset":tr)"}) {
        CAPTURE(body);
        WebBench bench;
        CHECK(answer_question(bench, body).status == 400);
        CHECK_FALSE(bench.unit.own_settings_reset.has_value());
    }
    WebBench broken;
    CHECK(answer_question(broken, R"({"reset":true)").text ==
          "The body is not complete JSON (byte 14); nothing was changed");
    WebBench full;
    full.unit.refuses = true;
    CHECK(answer_question(full, "{}").status == 400);
    CHECK(answer_question(full, "{}").text == "The extra settings of Open Thermostat cannot be saved");
    WebBench form;
    CHECK(form.post("/extras-seen", "{}").status == 415);
    WebBench locked;
    locked.protect("secret-1");
    CHECK(answer_question(locked, "{}").status == 401);
}

TEST_CASE("while our settings cannot be stored, a request changes the others and names ours") {
    WebBench bench;
    bench.unit.readings.own_settings.can_be_stored = false;
    bench.unit.values.mark_unset(Id::PidFloor);
    const Answer saved = bench.post("/save-config", R"({"pidFloor":37,"boostMinutes":90,"chMax":55})");
    CHECK(saved.status == 400);
    CHECK(saved.text == "Not taken: boostMinutes, pidFloor. Everything else in the request is saved");
    CHECK(bench.unit.values.get<Id::ChLimit>() == 55.0F);
    CHECK(bench.unit.values.get<Id::PidFloor>() == 0.0F);
    CHECK(bench.unit.values.is_unset(Id::PidFloor));
    CHECK(bench.unit.values.get<Id::BoostMinutes>() == 60);
    CHECK_FALSE(bench.unit.values.unsaved()[index_of(Id::BoostMinutes)]);  // the storage is not asked in vain
    CHECK(bench.unit.values.unsaved()[index_of(Id::ChLimit)]);

    const Answer restored = bench.post("/upload-config", R"({"pidFloor":37,"chLimit":60})");
    CHECK(restored.status == 200);
    CHECK(restored.text == "OK. Skipped, because the value cannot be used: pidFloor");
    CHECK(bench.unit.values.get<Id::ChLimit>() == 60.0F);
    CHECK(bench.unit.values.get<Id::PidFloor>() == 0.0F);

    bench.unit.readings.own_settings.can_be_stored = true;
    CHECK(bench.post("/save-config", R"({"pidFloor":37})").status == 200);
    CHECK(bench.unit.values.get<Id::PidFloor>() == 37.0F);
}

TEST_CASE("while the PID floor cannot be stored, the page does not take away the CH min that stands for it") {
    WebBench bench;
    bench.unit.readings.own_settings.can_be_stored = false;
    bench.unit.values.set<Id::ChMin>(37.0F);
    bench.unit.values.mark_saved(Id::ChMin);
    const Answer moved = bench.post("/save-config", R"({"pidFloor":37,"chMin":0,"chMax":55})");
    CHECK(moved.text == "Not taken: chMin, pidFloor. Everything else in the request is saved");
    CHECK(bench.unit.values.get<Id::ChMin>() == 37.0F);
    CHECK_FALSE(bench.unit.values.unsaved()[index_of(Id::ChMin)]);
    CHECK(bench.unit.values.get<Id::ChLimit>() == 55.0F);
    CHECK(bench.post("/upload-config", R"({"pidFloor":37,"chMin":0})").text ==
          "OK. Skipped, because the value cannot be used: chMin, pidFloor");
    CHECK(bench.unit.values.get<Id::ChMin>() == 37.0F);

    CHECK(bench.post("/save-config", R"({"chMin":0})").status == 200);  // alone it is a wish like any other
    CHECK(bench.unit.values.get<Id::ChMin>() == 0.0F);
    bench.unit.values.set<Id::ChMin>(37.0F);
    bench.unit.readings.own_settings.can_be_stored = true;
    CHECK(bench.post("/save-config", R"({"pidFloor":37,"chMin":0})").status == 200);
    CHECK(bench.unit.values.get<Id::ChMin>() == 0.0F);
    CHECK(bench.unit.values.get<Id::PidFloor>() == 37.0F);
}

TEST_CASE("a password without room does not keep a setting of ours that cannot be stored") {
    WebBench bench;
    bench.unit.readings.own_settings.can_be_stored = false;
    bench.unit.values.set<Id::ChMin>(37.0F);
    std::size_t length = ot3::settings::TextPool::kCapacity;
    while (!bench.unit.values.set(Id::Schedule, std::string_view(std::string(length, ' ')))) {
        REQUIRE(--length > 0);
    }
    const Answer answer = bench.post("/save-config", R"({"pidFloor":37,"chMin":0,"webAuthPass":"secret"})");
    CHECK(answer.status == 400);
    CHECK(answer.text == "no room for this text");
    CHECK(bench.unit.values.get<Id::PidFloor>() == 0.0F);
    CHECK(bench.unit.values.get<Id::ChMin>() == 37.0F);
}

TEST_CASE("decision 59: a hot water setpoint without a sense is not taken over the WebSocket either") {
    ot3::network::WebDeviations fixes;
    fixes.targets_limited = false;  // that one would hide it
    WebBench bench(fixes);
    bench.message("w_target=55");
    CHECK(bench.unit.values.get<Id::DhwSp>() == 55.0F);
    bench.message("w_target=555");
    CHECK(bench.unit.values.get<Id::DhwSp>() == 55.0F);

    WebBench original(ot3::test::kOriginalWeb);
    original.message("w_target=555");
    CHECK(original.unit.values.get<Id::DhwSp>() == 555.0F);
}

}  // namespace
