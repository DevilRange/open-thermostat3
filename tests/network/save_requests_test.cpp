#include <doctest/doctest.h>

#include <string>

#include "settings_bench.h"
#include "vectors.h"
#include "web_bench.h"

namespace {

using namespace ot3::test;
using ot3::json::Value;
using ot3::settings::Id;
using ot3::settings::Settings;

/// The body of a request in 03-http.json: a text as it was sent, or an object.
std::string body_of(const Value& run) {
    const Value& body = run["body"];
    std::string text = body.type() == Value::Type::String ? body.text() : to_json(body);
    if (const Value* length = run.find("body_length"); length != nullptr && length->integer<std::size_t>() > 1000) {
        text.resize(length->integer<std::size_t>(), ' ');  // the file has only the beginning
    }
    return text;
}

void check_changes(const Settings& settings, std::uint32_t before, const Value& changes) {
    for (const auto& [key, value] : changes.members()) {
        CAPTURE(key);
        if (key != "webAuthHash") {  // has a random salt
            CHECK(settings.value(id_of(key)) == value_for(id_of(key), value));
        }
    }
    for (const auto& row : ot3::settings::kTable) {
        CAPTURE(row.key);
        CHECK(settings.changed_since(row.id, before) == changes.has(row.key));
    }
}

TEST_CASE("requests of 03-http.json that save settings: status, text and effect of the original") {
    const Value http = load_vectors("03-http.json");
    std::size_t runs = 0;
    for (const Value& run : http["requests"].items()) {
        const std::string& path = run["url"].text();
        if (run["method"].text() != "POST" || !path.starts_with("/save-")) {
            continue;
        }
        WebBench bench(kOriginalWeb);
        const std::string body = body_of(run);
        CAPTURE(body.substr(0, 60));
        REQUIRE((run.find("body_length") == nullptr || body.size() == run["body_length"].integer<std::size_t>() ||
                 body.size() + 1 == run["body_length"].integer<std::size_t>()));
        const Answer answer = bench.post(path, body);
        CHECK(run["status"].text().starts_with(std::to_string(answer.status)));
        CHECK(answer.text == run["text"].text());
        check_changes(bench.unit.values, 0, run["changes"]);
        ++runs;
    }
    CHECK(runs == 9);
}

TEST_CASE("save_config_effects and other_requests of 03-settings.json through the web") {
    const Value vectors = load_vectors("03-settings.json");
    std::size_t runs = 0;
    for (const char* list : {"save_config_effects", "other_requests"}) {
        for (const Value& run : vectors[list].items()) {
            const std::string& path = run["url"].text();
            if (ot3::network::find_route(Method::Post, path) == nullptr) {
                continue;
            }
            WebBench bench(kOriginalWeb);
            for (const auto& [key, value] : run["before"].members()) {
                REQUIRE(bench.unit.values.set(id_of(key), value_for(id_of(key), value)));
            }
            const std::uint32_t before = bench.unit.values.revision();
            const std::string body = to_json(run["body"]);
            CAPTURE(path);
            CAPTURE(body);
            const Answer answer = bench.post(path, body);
            CHECK(answer.status == run["status"].integer<int>());
            CHECK(answer.text == run["text"].text());
            check_changes(bench.unit.values, before, run["changes"]);
            ++runs;
        }
    }
    CHECK(runs == vectors["save_config_effects"].size() + vectors["other_requests"].size());
}

TEST_CASE("save_config_pidIntegral: the value goes to the main loop, 0 does not") {
    WebBench bench;
    CHECK(bench.post("/save-config", R"({"pidIntegral":0})").text ==
          "Not taken: pidIntegral. Everything else in the request is saved");
    CHECK_FALSE(bench.unit.integral_set.has_value());
    CHECK(bench.post("/save-config", R"({"pidIntegral":-3})").status == 200);
    CHECK(bench.unit.integral_set == -3.0F);
}

TEST_CASE("B43: errors of the request get 400, with the texts of the original") {
    WebBench bench;
    const Answer answer = bench.post("/save-member-id", R"({"memberId":256})");
    CHECK(answer.status == 400);
    CHECK(answer.text == "Payload should contain a 'memberId' property of type uint8_t");
}

TEST_CASE("B42: broken JSON changes nothing, and the answer tells where it breaks") {
    for (const char* path :
         {"/save-config", "/save-sensor-config", "/save-schedule", "/save-member-id", "/save-max-mod-level"}) {
        WebBench bench;
        const Answer answer = bench.post(path, R"({"chMin":35,"skd_en":tru)");
        CHECK(answer.status == 400);
        CHECK(answer.text == "The body is not complete JSON (byte 25); nothing was changed");
        CHECK(bench.unit.values.revision() == 0);
    }
    WebBench bench;
    CHECK(bench.post("/save-config", "nonsense").text == "The body is not complete JSON (byte 2); nothing was changed");
}

TEST_CASE("a main loop without time: 503 and nothing has changed") {
    WebBench bench;
    bench.unit.is_busy = true;
    CHECK(bench.post("/save-config", R"({"chMin":35})").status == 503);
    CHECK(bench.get("/config-state").status == 503);
    bench.unit.is_busy = false;
    CHECK(bench.unit.values.revision() == 0);
}

TEST_CASE("what is refused never reaches the main loop") {
    WebBench bench;
    bench.protect("secret");
    const std::string cookie = bench.cookie_for("secret");
    const int jobs = bench.unit.jobs;
    CHECK(bench.post("/save-config", R"({"chMin":35})").status == 401);
    CHECK(bench.get("/config-state").status == 401);
    CHECK(bench.get("/no-such-address").status == 404);
    CHECK(bench.post("/config-state", "{}").status == 404);
    CHECK(bench.post("/save-config", "", cookie).status == 400);
    CHECK(bench.post("/save-config", std::string(16'385, ' '), cookie).status == 400);
    CHECK(bench.unit.jobs == jobs);
}

}  // namespace
