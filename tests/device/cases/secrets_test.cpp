// No password, key or token in anything that the unit writes about itself. The ways in are page, restored backup,
// login, `Authorization: Bearer`, broker and console; each secret is set, changed, sent wrong and refused by the
// storage. A password typed on the screen: network_name_test.cpp; the set-up page: tests/network/portal_test.cpp. What
// ESP-IDF itself writes is not in this simulation.
#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "cases/unit_bench.h"
#include "commands.h"
#include "console.h"
#include "esp_log.h"
#include "ot3/mqtt_log.h"
#include "ot3/mqtt_topics.h"
#include "printed_text.h"
#include "sim/board.h"
#include "sim/kernel.h"
#include "sim/trace.h"
#include "web_requests.h"

namespace {

using ot3::device_test::UnitBench;
using ot3::network::Answer;
using ot3::network::Digest;
using ot3::network::MainLoop;
using ot3::network::Method;
using ot3::settings::Id;
using ot3::test::PrintedText;

/// Every secret of these tests has this word in it, so that a part of one is found as well.
const std::string kMark = "Xq7";

constexpr std::array kSecrets{Id::MqttPass,  Id::WeatherApi, Id::OpenWeatherApi,
                              Id::RemoteJwt, Id::RemotePass, Id::WebAuthHash};

/// Good enough to tell passwords apart. The real one is tested in tests/network.
class SumCrypto final : public ot3::network::Crypto {
public:
    void fill_with_random(std::span<std::uint8_t> target) override { std::ranges::fill(target, std::uint8_t{0xA5}); }
    void start_hash() override { sum_ = 1; }
    void add_to_hash(std::span<const std::uint8_t> piece) override {
        for (const std::uint8_t byte : piece) {
            sum_ = (sum_ * 31U) + byte;
        }
    }
    [[nodiscard]] Digest finish_hash() override {
        Digest digest{};
        for (std::size_t i = 0; i < digest.size(); ++i) {
            digest.at(i) = static_cast<std::uint8_t>((sum_ >> (8 * (i % 4))) + i);
        }
        return digest;
    }

private:
    std::uint32_t sum_ = 1;
};

/// The unit with everybody who can send it a secret.
class Rig {
public:
    Rig() {
        bench->start();
        console.start();
    }

    /// With `authorization` from somebody who has not signed in.
    Answer post(std::string_view path, std::string_view body, std::string_view authorization = {}) {
        main([&](MainLoop& unit) { web.take(ot3::network::login_rule(unit.settings(), {})); });
        const ot3::network::Request request{.method = Method::Post,
                                            .path = path,
                                            .accept = {},
                                            .authorization = authorization,
                                            .content_type = "application/json",
                                            .cookie = authorization.empty() ? cookie_ : std::string_view(),
                                            .body = body};
        ot3::network::Request headers = request;
        headers.body = {};
        const auto refusal = web.refuse_early(headers, body.size(), kNowS);
        const Answer answer = refusal ? *refusal : web.answer(request, kNowS);
        if (answer.cookie == ot3::network::CookieChange::Set) {
            session = std::string(answer.session.data(), answer.session.size());
            cookie_ = "otsess=" + session;
        }
        return answer;
    }
    void publish(const std::string& command, const std::string& payload) {
        const std::string topic(ot3::mqtt::Topics(kId, true).command(command).view());
        broker.take(
            {.topic = topic, .payload = payload, .total = payload.size(), .retained = ot3::network::Retained(false)});
    }
    /// What the console writes, without the echo of the line. Whoever types a password sees it, as in the original.
    void type(const std::string& line) {
        ot3::sim::ConsoleText& text = ot3::sim::Board::current().console();
        text.shown.clear();
        text.typed = line + "\n";
        while (!text.typed.empty()) {
            console.pass(0);
        }
        REQUIRE(text.shown.starts_with(line + "\n"));
        text.shown.erase(0, line.size());
        listen();
    }
    /// What the console has written since the last time.
    void listen() { answers += std::exchange(ot3::sim::Board::current().console().shown, {}); }
    void main(const std::function<void(MainLoop&)>& job) { CHECK(bench->unit().in_main_loop(job)); }

    static constexpr std::uint32_t kNowS = 100;
    std::unique_ptr<UnitBench> bench = std::make_unique<UnitBench>();
    std::string answers;  ///< of the console
    std::string session;  ///< of the browser that has signed in

private:
    inline static const ot3::mqtt::DeviceId kId{ot3::mqtt::MacAddress{2, 0, 0, 0, 0, 1}};
    SumCrypto crypto_;
    std::vector<char> buffer_ = std::vector<char>(24'576);
    std::vector<char> memory_ = std::vector<char>(ot3::mqtt::kLongestIncoming);
    std::unique_ptr<ot3::network::Readings> readings_ = std::make_unique<ot3::network::Readings>();
    std::string cookie_;

public:
    ot3::network::WebRequests web{bench->unit(), crypto_, buffer_, *readings_};
    ot3::network::Commands broker{bench->unit(), crypto_, kId, memory_};
    ot3::app::Console console{bench->side.main_loop(), bench->network, bench->settings};
};

/// Everything that the unit writes while `body` runs in its main loop.
std::string written(ot3::sim::FlashFault fault, const std::function<void(Rig&)>& body) {
    std::string console;
    PrintedText log;
    ot3::sim::Trace trace;
    ot3::sim::Kernel kernel(trace);
    ot3::sim::Board board(kernel);
    board.break_flash(fault);
    bool finished = false;
    kernel.start_main([&] {
        const auto rig = std::make_unique<Rig>();
        body(*rig);
        console = rig->answers;
        finished = true;
        kernel.end_task();
    });
    kernel.run_until(60'000);
    const std::string text = log.end();
    CHECK(finished);
    return text + console;
}

/// The names of the secrets for `/save-config` and the MQTT command `config`. A backup has those of the storage.
struct SentName {
    Id id;
    std::string_view name;
};
constexpr std::array kSentNames{
    SentName{Id::MqttPass, "mqttPassword"},
    SentName{Id::WeatherApi, "weatherApiKey"},
    SentName{Id::OpenWeatherApi, "openWeatherMapApiKey"},
    SentName{Id::RemotePass, "remotePassword"},
};

/// All of them with this value, and a password for the page.
std::string config_with(const std::string& value) {
    std::string body = R"({"webAuthEn":true,"webAuthPass":")" + kMark + value + '"';
    for (const auto& [id, name] : kSentNames) {
        body += ",\"" + std::string(name) + "\":\"" + kMark + value + '"';
    }
    return body + '}';
}
std::string backup_with(const std::string& value) {
    std::string body;
    for (const Id id : kSecrets) {
        body +=
            (body.empty() ? "{\"" : ",\"") + std::string(ot3::settings::row_of(id).key) + "\":\"" + kMark + value + '"';
    }
    return body + '}';
}

/// Whether the secrets of a way have come in: a search for something that was never there would find nothing either.
void check_arrival(Rig& rig, std::span<const Id> ids, const std::string& value) {
    CAPTURE(value);
    for (const Id id : ids) {
        CAPTURE(ot3::settings::row_of(id).key);
        CHECK(std::get<std::string_view>(rig.bench->values.value(id)) == kMark + value);
    }
}

/// Page, backup and broker, each with values of its own.
void send_secrets(Rig& rig, const std::string& value, bool can_arrive) {
    constexpr std::array kByConfig{Id::MqttPass, Id::WeatherApi, Id::OpenWeatherApi, Id::RemotePass};
    constexpr std::array kByBackup{Id::MqttPass, Id::WeatherApi, Id::OpenWeatherApi, Id::RemotePass, Id::RemoteJwt};
    static_cast<void>(rig.post("/save-config", config_with("page" + value)));
    static_cast<void>(rig.post("/login", R"({"password":")" + kMark + "page" + value + "\"}"));
    if (can_arrive) {
        check_arrival(rig, kByConfig, "page" + value);
    }
    static_cast<void>(rig.post("/upload-config", backup_with("file" + value)));
    if (can_arrive) {
        check_arrival(rig, kByBackup, "file" + value);
    }
    rig.publish("config", config_with("broker" + value));
    if (can_arrive) {
        check_arrival(rig, kByConfig, "broker" + value);
    }
    static_cast<void>(rig.post("/login", R"({"password":")" + kMark + "broker" + value + "\"}"));
}

void use_everything(Rig& rig, bool storage_works) {
    const std::string too_long(3'000, 'x');
    for (const std::string& value : {std::string("First"), std::string("Second"), too_long}) {
        send_secrets(rig, value, storage_works && value != too_long);
        rig.publish(kMark, value);                    // a topic that is none of ours
        rig.publish("room_setpoint", kMark + value);  // a password in the wrong place
        static_cast<void>(rig.post("/save-config", R"({"mqttPassword":")" + kMark + value + "\"}"));
        static_cast<void>(rig.post("/save-config", config_with(value) + "x"));  // what is behind the end is ignored
        static_cast<void>(rig.post("/login", R"({"password":")" + kMark + value + "\"}"));
    }
    for (const Id id : kSecrets) {
        rig.type("prefs set " + std::string(ot3::settings::row_of(id).key) + ' ' + kMark + "typed");
    }
    for (const char* line : {"mqtt 192.0.2.7 user Xq7typed", "6 Xq7typed", "wifi set Home Xq7typed",
                             "wifi Home Xq7typed", "prefs show", "wifi", "mqtt", "help", "6"}) {
        rig.type(line);
    }
    rig.bench->network.set_wifi("Home", kMark + "screen");
    for (int pass = 0; pass < 100; ++pass) {
        rig.bench->network.pass();
        rig.bench->settings.save_if_due(ot3::board::now_ms());
        rig.console.pass(ot3::board::now_ms());
        ot3::board::wait_ms(100);
    }
    rig.listen();
}

/// The OpenTherm log in every format that goes to the broker.
void write_boiler_log(Rig& rig) {
    rig.main([](MainLoop& unit) { unit.settings().set<Id::OtMqttOut>(std::uint8_t{1}); });
    rig.bench->side.work();
    rig.bench->boiler.start(ot3::board::now_ms(), {});
    for (int pass = 0; pass < 20; ++pass) {
        static_cast<void>(rig.bench->main_loop_and_boiler(ot3::board::now_ms()));
        ot3::board::wait_ms(250);
    }
    rig.main([&](MainLoop& unit) {
        CHECK_FALSE(unit.traffic_log().empty());
        std::array<char, ot3::mqtt::log_size(ot3::mqtt::kMostLogEntries)> buffer{};
        for (const std::uint8_t format : std::array<std::uint8_t, 4>{1, 2, 3, 4}) {
            rig.answers +=
                ot3::mqtt::write_log(ot3::mqtt::log_format(format), unit.traffic_log(), true, buffer).value();
        }
    });
}

}  // namespace

TEST_CASE("no secret in the log and on the console, whatever happens to it") {
    for (const auto fault : {ot3::sim::FlashFault::None, ot3::sim::FlashFault::WriteText}) {
        CAPTURE(static_cast<int>(fault));
        std::string hash;
        std::string session;
        const std::string text = written(fault, [&](Rig& rig) {
            use_everything(rig, fault == ot3::sim::FlashFault::None);
            write_boiler_log(rig);
            static_cast<void>(rig.post("/save-config", R"({"webAuthEn":true,"webAuthPass":"Xq7last"})"));
            CHECK(rig.post("/login", R"({"password":"Xq7last"})").status == 200);
            CHECK(rig.post("/api/set", R"({"outsideTemp":"5"})", "Bearer Xq7last").status == 200);
            CHECK(rig.post("/api/set", R"({"outsideTemp":"5"})", "Bearer Xq7bearer").status == 401);
            session = rig.session;
            hash = rig.bench->values.get<Id::WebAuthHash>();
            CHECK(rig.bench->values.get<Id::MqttPass>() == "Xq7typed");  // they have really arrived
            CHECK(rig.bench->values.get<Id::RemotePass>() == "Xq7typed");
            static_cast<void>(rig.post("/login", R"({"password":"Xq7wrong"})"));
            static_cast<void>(rig.post("/login", kMark));
        });
        CAPTURE(text);
        CHECK(text.find("mqttPass") != std::string::npos);  // the text is there, and names the setting
        CHECK(text.find(kMark) == std::string::npos);
        REQUIRE(hash.size() == 96);
        CHECK(text.find(hash.substr(0, 16)) == std::string::npos);
        CHECK(text.find(hash.substr(80)) == std::string::npos);
        REQUIRE_FALSE(session.empty());
        CHECK(text.find(session) == std::string::npos);
    }
}

TEST_CASE("the search above finds a secret in a line of every level") {
    const std::string secret = kMark + "planted";
    const std::string text = written(ot3::sim::FlashFault::None, [&](Rig&) {
        ESP_LOGE("test", "%s", secret.c_str());
        ESP_LOGW("test", "%s", secret.c_str());
        ESP_LOGI("test", "%s", secret.c_str());
    });
    CHECK(text.find("E test: " + secret) != std::string::npos);
    CHECK(text.find("W test: " + secret) != std::string::npos);
    CHECK(text.find("I test: " + secret) != std::string::npos);
}
