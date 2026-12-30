// Every POST either acts or says why not. A new route without an entry here fails the test.
#include <doctest/doctest.h>

#include <algorithm>
#include <functional>
#include <string>
#include <vector>

#include "routes.h"
#include "settings_bench.h"
#include "web_bench.h"

namespace {

using namespace ot3::test;
using ot3::network::HybridAction;
using ot3::network::Reset;
using ot3::settings::Id;

struct Case {
    std::string path;
    std::string body;
    std::function<bool(WebBench&)> has_acted;
    bool can_be_refused = false;  ///< by the rest of the unit
};

constexpr std::uint32_t kPassMs = 1000;

std::vector<Case> cases() {
    return {
        {"/save-config", R"({"chMax":55})", [](WebBench& b) { return b.unit.values.get<Id::ChLimit>() == 55.0F; }},
        {"/save-config", R"({"pidIntegral":40})", [](WebBench& b) { return b.unit.integral_set == 40.0F; }, true},
        {"/save-sensor-config", R"({"mode":"MQTT"})",
         [](WebBench& b) { return b.unit.values.get<Id::TempSource>() == 1; }},
        {"/save-schedule", R"({"skd_en":true})", [](WebBench& b) { return b.unit.values.get<Id::ScheduleEn>(); }},
        {"/save-member-id", R"({"memberId":7})", [](WebBench& b) { return b.unit.values.get<Id::MemberId>() == 7; }},
        {"/save-max-mod-level", R"({"maxRelModLevel":60,"loopMaxRelModLevel":true})",
         [](WebBench& b) { return b.unit.values.get<Id::ModLevel>() == 60; }},
        {"/upload-config", R"({"roomSp":19.5})", [](WebBench& b) { return b.unit.values.get<Id::RoomSp>() == 19.5F; }},
        {"/reset-config", "{}", [](WebBench& b) { return b.unit.values.get<Id::ChLimit>() == 0.0F; }},
        {"/api/set", R"({"roomTemp":21.5})",
         [](WebBench& b) { return b.unit.sensor_pass().pushed_room().reading(kPassMs).value_c == 21.5F; }},
        {"/api/set", R"({"outsideTemp":-4.5})",
         [](WebBench& b) { return b.unit.sensor_pass().pushed_outside().reading(kPassMs).value_c == -4.5F; }},
        {"/api/set", R"({"ierr":41})", [](WebBench& b) { return b.unit.integral_set == 41.0F; }, true},
        {"/pid-ierr", R"({"ierr":42})", [](WebBench& b) { return b.unit.integral_set == 42.0F; }, true},
        {"/hold", R"({"mode":"boost"})", [](WebBench& b) { return b.unit.hold_wanted.has_value(); }, true},
        {"/algo-action", R"({"action":"calibrate"})",
         [](WebBench& b) { return b.unit.hybrid_action == HybridAction::Calibrate; }, true},
        {"/algo-action", R"({"action":"legionella"})",
         [](WebBench& b) { return b.unit.hybrid_action == HybridAction::HeatWater; }, true},
        {"/extras-seen", R"({"reset":true})", [](WebBench& b) { return b.unit.own_settings_reset == true; }, true},
        {"/start-scan", "{}", [](WebBench& b) { return b.unit.scan_started; }, true},
        {"/restart", "{}", [](WebBench& b) { return b.unit.restart_after_ms > 0; }},
        {"/reset-wifi", "{}", [](WebBench& b) { return b.unit.reset_kind == Reset::Wifi; }},
    };
}

/// Answered by the web server alone; sign_in_test.cpp has them.
bool is_sign_in(std::string_view path) {
    return path == "/login" || path == "/logout";
}

void prepare(WebBench& bench) {
    bench.unit.choose_pushed_sources();
    bench.unit.values.set<Id::ChLimit>(50.0F);
}

ot3::network::Answer send(WebBench& bench, const Case& wanted) {
    return bench.send(
        {.method = Method::Post, .path = wanted.path, .content_type = "application/json", .body = wanted.body});
}

TEST_CASE("every POST route is in this list") {
    const std::vector<Case> known = cases();
    for (const ot3::network::Route& route : ot3::network::all_routes()) {
        CAPTURE(route.path);
        const bool has_case = std::ranges::any_of(known, [&route](const Case& one) { return one.path == route.path; });
        CHECK((route.method == Method::Get || is_sign_in(route.path) || has_case));
    }
}

TEST_CASE("OK only with an effect") {
    for (const Case& one : cases()) {
        CAPTURE(one.path);
        CAPTURE(one.body);
        WebBench bench;
        prepare(bench);
        CHECK_FALSE(one.has_acted(bench));
        CHECK(send(bench, one).status == 200);
        CHECK(one.has_acted(bench));
    }
}

TEST_CASE("without an effect an error that says why") {
    for (const Case& one : cases()) {
        CAPTURE(one.path);
        CAPTURE(one.body);
        WebBench busy;
        prepare(busy);
        busy.unit.is_busy = true;
        const auto answer = send(busy, one);
        CHECK(answer.status == 503);
        CHECK_FALSE(answer.text.empty());
        CHECK_FALSE(one.has_acted(busy));
        if (one.can_be_refused) {
            WebBench refusing;
            prepare(refusing);
            refusing.unit.refuses = true;
            const auto refusal = send(refusing, one);
            CHECK(refusal.status == 400);
            CHECK(refusal.text.size() > 2);
            CHECK_FALSE(one.has_acted(refusing));
        }
    }
}

}  // namespace
