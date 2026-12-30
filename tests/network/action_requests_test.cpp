#include <doctest/doctest.h>

#include <string>

#include "live_message.h"
#include "ot3/update/state_text.h"
#include "settings_bench.h"
#include "vectors.h"
#include "web_bench.h"

namespace {

using namespace ot3::test;
using ot3::json::Value;
using ot3::settings::Id;

constexpr std::string_view kJson = "application/json";

const Value& vectors() {
    static const Value kVectors = load_vectors("03-http.json");
    return kVectors;
}

/// What the room and the outside sensor of the pushed values have.
struct Pushed {
    std::optional<float> room;
    std::optional<float> outside;
};
Pushed pushed(WebBench& bench) {
    const auto value = [&bench](const ot3::control::PushedTemperature& source) {
        const ot3::control::SensorReading reading = source.reading(bench.unit.pass_ms);
        return reading.good ? std::optional(reading.value_c) : std::nullopt;
    };
    ot3::control::SettingsPass& sensors = bench.unit.sensor_pass();
    return {.room = value(sensors.pushed_room()), .outside = value(sensors.pushed_outside())};
}

TEST_CASE("api_set_and_pid_ierr: status, text and the room value of the original") {
    for (const Value& run : vectors()["api_set_and_pid_ierr"].items()) {
        WebBench bench(kOriginalWeb);
        bench.unit.choose_pushed_sources();
        const std::string body = to_json(run["body"]);
        CAPTURE(body);
        const Answer answer = bench.post(run["url"].text(), body);
        CHECK(answer.status == run["status"].integer<int>());
        CHECK(answer.text == run["text"].text());
        const Pushed values = pushed(bench);
        REQUIRE(values.room.has_value() == !run["room_received"].is_null());
        if (values.room.has_value()) {
            CHECK(*values.room == static_cast<float>(run["room_received"].number()));
        }
        CHECK_FALSE(values.outside.has_value());
        CHECK_FALSE(bench.unit.integral_set.has_value());
    }
}

TEST_CASE("B40, ierr_value_is_not_used: ours uses the value sent, whatever stood in the variable") {
    std::size_t runs = 0;
    for (const Value& run : vectors()["ierr_value_is_not_used"].items()) {
        if (run[1].text() == "url") {
            continue;
        }
        WebBench bench;
        CHECK(bench.post(run[1].text(), R"({"ierr":)" + to_json(run[2]) + "}").status == 200);
        const float sent = run[2].type() == Value::Type::String ? 12.5F : static_cast<float>(run[2].number());
        CHECK(bench.unit.integral_set == sent);
        ++runs;
    }
    CHECK(runs == 18);
    WebBench bench;
    CHECK(bench.post("/pid-ierr", R"({"roomTemp":20})").status == 200);
    CHECK_FALSE(bench.unit.integral_set.has_value());
}

TEST_CASE("B41: outsideTemp counts like the value by MQTT, only while this source is selected") {
    WebBench bench;
    CHECK(bench.post("/api/set", R"({"outsideTemp":5})").text ==
          "OK, but not used: outsideTemp (another source is chosen)");
    CHECK_FALSE(pushed(bench).outside.has_value());
    bench.unit.choose_pushed_sources();
    CHECK(bench.post("/api/set", R"({"outsideTemp":"-3.5"})").status == 200);
    CHECK(pushed(bench).outside == -3.5F);
}

TEST_CASE("/api/set: a bad field does not stop the others, the answer names the first bad one") {
    WebBench bench;
    bench.unit.choose_pushed_sources();
    const Answer answer = bench.post("/api/set", R"({"ierr":"x","roomTemp":"","outsideTemp":7})");
    CHECK(answer.status == 400);
    CHECK(answer.text == "ierr is not a valid number");
    CHECK_FALSE(pushed(bench).room.has_value());
    CHECK(pushed(bench).outside == 7.0F);
    const std::string long_text = R"({"roomTemp":")" + std::string(500, '1') + "\"}";
    CHECK(bench.post("/api/set", long_text).text == "roomTemp is not a valid number");
    CHECK(bench.post("/api/set", R"({"roomTemp":20)").text ==
          "The body is not complete JSON (byte 15); nothing was changed");
    CHECK_FALSE(pushed(bench).room.has_value());
}

TEST_CASE("decision 32: a refused /api/set warns until the next room value is taken, by whatever way") {
    using Health = ot3::network::RoomSensorReadings::Health;
    WebBench bench;
    const auto choose = [&bench](ot3::control::RoomSource source) {
        bench.unit.values.set<Id::TempSource>(static_cast<std::int32_t>(source));
    };
    bench.unit.choose_pushed_sources();
    choose(ot3::control::RoomSource::Pushed);
    bench.unit.readings.room_sensor.health = Health::Good;
    const auto state = [&bench] { return ot3::json::parse(bench.get("/system-status").text)["sensorState"].text(); };
    const auto push = [&bench](float value_c) {
        return bench.unit.sensor_pass().pushed_room().push(bench.unit.pass_ms, value_c);
    };
    REQUIRE(push(20.0F) == ot3::control::PushResult::Taken);
    CHECK(state() == "OK");
    for (const char* refused : {R"({"roomTemp":20)", R"({"roomTemp":"warm"})", R"({"roomTemp":300})"}) {
        CAPTURE(refused);
        CHECK(bench.post("/api/set", refused).status == 400);
        CHECK(state() == "WARNING");
        CHECK(bench.post("/api/set", R"({"roomTemp":21})").status == 200);
        CHECK(state() == "OK");
    }
    CHECK(bench.post("/api/set", R"({"roomTemp":21,"ierr":"x"})").status == 400);
    CHECK(state() == "OK");  // the room value of the same request was taken

    CHECK(bench.post("/api/set", "{").status == 400);
    bench.unit.readings.room_sensor.health = Health::Failed;
    CHECK(state() == "FAILED");
    bench.unit.readings.room_sensor.health = Health::Good;
    CHECK(state() == "WARNING");
    choose(ot3::control::RoomSource::Builtin);
    CHECK(state() == "OK");  // the built-in sensor has nothing to do with it
    choose(ot3::control::RoomSource::Pushed);
    REQUIRE(push(21.5F) == ot3::control::PushResult::Taken);  // over MQTT
    CHECK(state() == "OK");
}

TEST_CASE("/api/set takes the password as Bearer, with exactly this spelling, no other address does") {
    WebBench bench;
    bench.protect("secret");
    const auto status = [&bench](std::string_view path, std::string_view authorization) {
        return bench
            .send({.method = Method::Post, .path = path, .authorization = authorization, .body = R"({"roomTemp":20})"})
            .status;
    };
    CHECK(status("/api/set", "Bearer secret") == 200);
    CHECK(status("/pid-ierr", "Bearer secret") == 401);
    for (const char* wrong : {"bearer secret", "Bearer  secret", "Basic secret", "Bearer", ""}) {
        CAPTURE(wrong);
        CHECK(status("/api/set", wrong) == 401);
        bench.now_s += 1000;
    }
}

TEST_CASE("B111: Bearer takes all passwords that can be set; longer ones do not count towards the lock") {
    for (const std::size_t length : {std::size_t{152}, std::size_t{153}, std::size_t{241}}) {
        const std::string password(length, 'a');
        const std::string authorization = "Bearer " + password;
        WebBench bench;
        bench.protect(password);
        const Request request{
            .method = Method::Post, .path = "/api/set", .authorization = authorization, .body = R"({"roomTemp":20})"};
        CHECK(bench.send(request).status == 200);
        WebBench original(kOriginalWeb);
        original.protect(password);
        CHECK(original.send(request).status == (length <= 152 ? 200 : 401));
    }
    WebBench bench;
    bench.protect("secret");
    const std::string authorization = "Bearer " + std::string(242, 'a');
    for (int i = 0; i < 20; ++i) {
        CHECK(bench.send({.method = Method::Post, .path = "/api/set", .authorization = authorization, .body = "{}"})
                  .status == 401);
    }
    CHECK(bench.log_in("secret").status == 200);
}

TEST_CASE("login and Bearer share counter and lock") {
    WebBench bench;
    bench.protect("secret");
    for (const char* wrong : {"a", "b", "c", "d"}) {
        CHECK(bench.log_in(wrong).status == 401);
    }
    const auto bearer = [&bench](std::string_view authorization) {
        return bench.send({.method = Method::Post, .path = "/api/set", .authorization = authorization, .body = "{}"})
            .status;
    };
    CHECK(bearer("Bearer e") == 401);
    CHECK(bench.log_in("secret").status == 429);
    CHECK(bearer("Bearer secret") == 401);
    bench.now_s += 30;
    CHECK(bearer("Bearer secret") == 200);
}

TEST_CASE("the same wrong password again and again does not lock, also over a change of the password") {
    for (const std::uint32_t period_s : {10U, 60U, 600U}) {
        CAPTURE(period_s);
        WebBench bench;
        bench.protect("old");
        const auto script = [&bench] {
            return bench.send({.method = Method::Post, .path = "/api/set", .authorization = "Bearer old", .body = "{}"})
                .status;
        };
        CHECK(script() == 200);
        CHECK(bench.post("/save-config", R"({"webAuthPass":"new"})", bench.cookie_for("old")).status == 200);
        for (int i = 0; i < 1000; ++i) {
            bench.now_s += period_s;
            REQUIRE(script() == 401);
            if (i % 7 == 0) {
                REQUIRE(bench.log_in("new").status == 200);
            }
        }
    }
}

TEST_CASE("requests of 03-http.json that act on the unit") {
    std::size_t runs = 0;
    for (const Value& run : vectors()["requests"].items()) {
        const std::string& path = run["url"].text();
        if (path != "/restart" && path != "/reset-config" && path != "/ota-progress") {
            continue;
        }
        WebBench bench(kOriginalWeb);
        bench.unit.values.set<Id::ChMin>(35.0F);
        const Value* const type = run.find("content_type");
        const bool is_post = run["method"].text() == "POST";
        const Answer answer =
            bench.send({.method = is_post ? Method::Post : Method::Get,
                        .path = path,
                        .content_type = type == nullptr || type->is_null() ? std::string_view() : type->text(),
                        .body = is_post ? "{}" : ""});
        CHECK(run["status"].text().starts_with(std::to_string(answer.status)));
        CHECK(answer.text == run["text"].text());
        CHECK(bench.unit.restart_after_ms == (path == "/restart" && answer.status == 200 ? 700 : 0));
        CHECK(bench.unit.values.get<Id::ChMin>() == (path == "/reset-config" ? 0.0F : 35.0F));
        CHECK_FALSE(bench.unit.reset_kind.has_value());
        ++runs;
    }
    CHECK(runs == 7);
}

TEST_CASE("the resets") {
    WebBench bench;
    const auto send = [&bench](std::string_view path) {
        return bench.send({.method = Method::Post, .path = path, .content_type = kJson, .body = "{}"});
    };
    CHECK(send("/reset-wifi").text == "Restarting into setup mode");
    CHECK(bench.unit.reset_kind == ot3::network::Reset::Wifi);
    // B144: with a storage that cannot be opened the application erases it, which takes a restart.
    for (const ot3::network::Storage flash : {ot3::network::Storage::Closed, ot3::network::Storage::NoFlash}) {
        bench.unit.flash = flash;
        bench.unit.reset_kind.reset();
        CHECK(send("/reset-config").status == 200);
        CHECK(bench.unit.reset_kind == ot3::network::Reset::Settings);
    }
    CHECK(bench.post("/reset-config", "{}").status == 415);
}

TEST_CASE("decision 32: a value that is missing does not take away the others") {
    for (const std::string_view body : {
             R"({"roomTemp":21.3,"outsideTemp":unavailable})",
             R"({"outsideTemp":unavailable,"roomTemp":21.3})",
             R"({"roomTemp":21.3,"outsideTemp":None})",
             R"({"roomTemp":21.3,"outsideTemp":nan})",
             R"({"roomTemp":21.3,"outsideTemp":})",
             R"({"outsideTemp":,"roomTemp":21.3})",
             R"({"roomTemp":21.3,})",
             R"({'roomTemp':21.3,'outsideTemp':None})",
         }) {
        CAPTURE(body);
        WebBench bench;
        bench.unit.choose_pushed_sources();
        const ot3::network::Answer answer = bench.post("/api/set", body);
        CHECK(answer.status == 200);
        CHECK(answer.text == "OK");
        CHECK(bench.unit.sensor_pass().pushed_room().reading(bench.unit.pass_ms).value_c == doctest::Approx(21.3));
        CHECK_FALSE(bench.unit.sensor_pass().pushed_outside().reading(bench.unit.pass_ms).ready);
    }
    WebBench bench;
    bench.unit.choose_pushed_sources();
    CHECK(bench.post("/pid-ierr", R"({"ierr":unknown})").status == 200);
    CHECK_FALSE(bench.unit.integral_set.has_value());
    // A number that was cut off is no number, and quoted words stay an error.
    CHECK(bench.post("/api/set", R"({"roomTemp":2)").status == 400);
    CHECK(bench.post("/api/set", R"({"roomTemp":21,5})").status == 400);
    CHECK(bench.post("/api/set", R"({"roomTemp":"unavailable"})").status == 400);
    CHECK_FALSE(bench.unit.sensor_pass().pushed_room().reading(bench.unit.pass_ms).ready);
}

TEST_CASE("B23: the answer to a restore names what was left out") {
    WebBench bench;
    CHECK(bench.post("/upload-config", R"({"roomSp":20,"chMode":"warm"})").text ==
          "OK. Skipped, because the value cannot be used: chMode");
    CHECK(bench.unit.values.get<Id::RoomSp>() == 20.0F);
    CHECK(bench.post("/upload-config", R"({"webAuthEn":true})").text ==
          "OK. This page is not protected until a password is set");
}

TEST_CASE("B144: without a storage the page works from memory until the next restart") {
    WebBench bench;
    bench.unit.flash = ot3::network::Storage::NoFlash;
    CHECK(bench.post("/save-config", R"({"chMax":55,"chMin":35,"mqttAddress":"192.0.2.7"})").status == 200);
    CHECK(bench.post("/upload-config", R"({"chMode":"heat","roomSp":21.5})").status == 200);
    const std::string config(bench.get("/config-state").text);
    CHECK(ot3::json::parse(config)["chMax"].number() == 55);
    CHECK(ot3::json::parse(config)["chMin"].number() == 35);
    CHECK(ot3::json::parse(config)["mqttAddress"].text() == "192.0.2.7");
    CHECK(ot3::network::take_live_message(bench.unit.values, {}, {}, "c_target=19") == 19.0F);
    CHECK_FALSE(ot3::network::take_live_message(bench.unit.values, {}, {}, "c_mode=off").has_value());
    CHECK(bench.unit.values.get<Id::RoomSp>() == 21.5F);  // the application sets it
    CHECK(bench.unit.values.get<Id::ChMode>() == "off");
    CHECK(ot3::json::parse(bench.get("/system-status").text)["nvsStatus"].text() == "FAILED");
}

TEST_CASE("a backup can be restored, and is refused as a whole if it does not fit") {
    WebBench bench;
    bench.unit.values.set<Id::ChMin>(37.0F);
    REQUIRE(bench.unit.values.set(Id::MqttPass, std::string_view("se\"cret")));
    const Answer backup = bench.get("/download-config");
    CHECK(backup.status == 200);
    CHECK(backup.type == ot3::network::ContentType::Json);
    const std::string file(backup.text);
    CHECK(ot3::json::parse(file).members().size() == ot3::settings::kTable.size());

    WebBench other;
    CHECK(other.post("/upload-config", file).status == 200);
    CHECK(other.unit.values.get<Id::ChMin>() == 37.0F);
    CHECK(other.unit.values.get<Id::MqttPass>() == "se\"cret");
    CHECK(other.post("/upload-config", file.substr(0, file.size() - 1)).status == 400);

    WebBench small({}, ot3::update::kStateTextBytes);
    CHECK(small.get("/download-config").status == 500);
}

TEST_CASE("/wifi-state") {
    WebBench bench;
    bench.unit.readings.wifi = {.name = "Home \"5G\"",
                                .signal_dbm = -58,
                                .address = "192.0.2.23",
                                .host_name = "diyless-thermostat-A1B2C3D4E5F6",
                                .setup_name = "",
                                .in_setup = false,
                                .connected = true};
    const Value state = ot3::json::parse(bench.get("/wifi-state").text);
    std::string names;
    for (const auto& [name, value] : state.members()) {
        names += name + " ";
    }
    CHECK(names == "ssid rssi ip host apSsid setupMode connected ");
    CHECK(state["ssid"].text() == "Home \"5G\"");
    CHECK(state["rssi"].number() == -58);
    CHECK(state["connected"].number() == 1);
}

TEST_CASE("/wifi-state tells a name of 32 bytes whole") {
    constexpr std::string_view kInTheDriver = "abcdefghijklmnopqrstuvwxyz012345Xq7 the password";
    WebBench bench;
    bench.unit.readings.wifi = {.name = kInTheDriver.substr(0, 32), .connected = true};
    const ot3::network::Answer answer = bench.get("/wifi-state");
    CHECK(ot3::json::parse(answer.text)["ssid"].text() == "abcdefghijklmnopqrstuvwxyz012345");
    CHECK(answer.text.find("Xq7") == std::string_view::npos);
}

}  // namespace
