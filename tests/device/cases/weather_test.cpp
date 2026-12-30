// Outside temperature from a weather service: from the settings through the main loop, a task of its own and ESP-IDF's
// HTTP client to the control and the page (spec 05b, section 8; decision 64; B06, B11). The server is one of the test.
#include <doctest/doctest.h>

#include <cmath>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <utility>

#include "cases/page_bench.h"
#include "ot3/board/time.h"
#include "settings_mapping.h"
#include "sim/board.h"
#include "sim/http_server.h"
#include "sim/kernel.h"
#include "sim/trace.h"
#include "state_answers.h"
#include "weather_part.h"
#include "weather_task.h"

namespace {

using ot3::board::now_ms;
using ot3::control::CurveOutside;
using ot3::device_test::PageBench;
using ot3::settings::Id;
using ot3::sim::HttpServer;
using ot3::update::LockHolder;

constexpr std::string_view kKey = "0123456789abcdef0123456789abcdef";
constexpr std::string_view kMild = R"({"main":{"temp":-3.5,"feels_like":-9.25,"pressure":1016},"name":"Nowhere"})";
constexpr std::string_view kCold = R"({"main":{"temp":-12,"feels_like":-20}})";
constexpr std::uint32_t kMinuteMs = 60'000;

class NoSensor final : public ot3::control::BuiltinSensorPort {
public:
    bool initialise() override { return false; }
    bool start_measurement() override { return false; }
    ot3::control::RawMeasurement read_measurement() override { return {}; }
};

/// The main loop of the unit as far as the weather needs it, 20 passes a second. As in Application::pass() the control
/// looks at the values with the time from the start of the pass, some ms before the answer was taken.
class Unit {
public:
    Unit() : page_(boiler_) {
        page_.values.set<Id::OutTempSrc>(static_cast<std::uint8_t>(ot3::control::OutsideSource::OpenWeatherMap));
        REQUIRE(page_.values.set(Id::OpenWeatherApi, kKey));
        page_.values.set<Id::LocationLat>(1.25F);  // a place in the sea
        page_.values.set<Id::LocationLng>(2.5F);
    }
    void go_on(std::uint32_t for_ms) {
        constexpr std::uint32_t kPassMs = 50;
        constexpr std::uint32_t kUntilWeatherMs = 5;
        for (std::uint32_t passed_ms = 0; passed_ms < for_ms; passed_ms += kPassMs) {
            const std::uint32_t pass_ms = now_ms();
            ot3::board::wait_ms(kUntilWeatherMs);
            const std::uint32_t before_ms = now_ms();
            weather_.pass(has_network);
            REQUIRE(now_ms() == before_ms);  // the main loop never waits
            const auto settings = ot3::app::control_settings(page_.values);
            static_cast<void>(page_.sensors().run(pass_ms, settings, false, {}, sensor_));
            ot3::board::wait_ms(kPassMs - kUntilWeatherMs);
        }
    }
    [[nodiscard]] float outside_c() { return page_.sensors().orders().outside_c; }
    [[nodiscard]] CurveOutside curve() { return page_.sensors().orders().curve_outside; }
    [[nodiscard]] bool page_has(std::string_view text) {
        const std::string answer = page_.page(ot3::network::write_thermostat_state);
        INFO(answer);
        const bool is_there = answer.find(text) != std::string::npos;
        CHECK_MESSAGE(is_there, text);
        return is_there;
    }
    ot3::settings::Settings& values() { return page_.values; }
    ot3::update::UpdateLock& lock() { return page_.unit().update_lock(); }

    bool has_network = true;

private:
    ot3::app::BoilerPart boiler_;
    PageBench page_;
    NoSensor sensor_;
    ot3::network::WeatherTask task_;
    ot3::network::WeatherPart weather_{page_.unit(), task_};
};

void run(const std::function<void(HttpServer&, Unit&)>& body) {
    constexpr std::uint32_t kLongestMs = 20U * 3'600'000U;
    std::unique_ptr<Unit> unit;  // outlives the kernel, because the weather task never ends
    ot3::sim::Trace trace;
    ot3::sim::Kernel kernel(trace);
    const ot3::sim::Board board(kernel);
    HttpServer server;
    server.answer = HttpServer::with(200, kMild);
    bool finished = false;
    kernel.start_main([&] {
        unit = std::make_unique<Unit>();
        body(server, *unit);
        unit->has_network = false;
        unit->go_on(kMinuteMs);  // so that no request is left
        finished = true;
        kernel.end_task();
    });
    kernel.run_until(kLongestMs);
    CHECK(finished);
    CHECK(server.open_connections == 0);
}

HttpServer::Answer in_pieces(std::string_view text, std::uint32_t every_ms) {
    HttpServer::Answer answer;
    for (const char character : text) {
        answer.pieces.push_back({.after_ms = every_ms, .bytes = std::string(1, character)});
    }
    return answer;
}

HttpServer::Answer without_length(std::string_view body) {
    HttpServer::Answer answer;
    answer.pieces.push_back({.after_ms = 0, .bytes = "HTTP/1.1 200 OK\r\n\r\n" + std::string(body)});
    return answer;
}

}  // namespace

TEST_CASE("the temperature of a weather service comes to the control and the page, every 10 minutes") {
    run([](HttpServer& server, Unit& unit) {
        unit.go_on(1'000);
        CHECK(unit.outside_c() == -3.5F);
        CHECK(
            unit.page_has(R"("openWeatherMapEnabled":true,"openWeatherMapConnected":true,"openWeatherMapTemp":-3.5)"));
        CHECK(unit.page_has(R"("openWeatherMapTempFeelsLike":-9.25)"));
        REQUIRE(server.requests.size() == 1);
        CHECK(server.hosts.back() == "api.openweathermap.org");
        // Nothing about the owner but what they have entered
        CHECK(server.requests.back() ==
              "GET /data/2.5/weather?lat=1.250000&lon=2.500000&units=metric&appid=0123456789abcdef0123456789abcdef "
              "HTTP/1.1\r\n"
              "User-Agent: ESP32 HTTP Client/1.0\r\nHost: api.openweathermap.org\r\n\r\n");
        server.answer = HttpServer::with(200, kCold);
        unit.go_on(9 * kMinuteMs);
        CHECK(server.requests.size() == 1);
        unit.go_on(kMinuteMs + 1'000);
        CHECK(server.requests.size() == 2);
        CHECK(unit.outside_c() == -12.0F);

        unit.values().set<Id::OutTempSrc>(static_cast<std::uint8_t>(ot3::control::OutsideSource::Diyless));
        unit.go_on(60 * kMinuteMs);
        CHECK(server.requests.size() == 2);  // the vendor's service is never asked (decision 65)
    });
}

TEST_CASE("an answer that does not tell its length ends with the connection") {
    run([](HttpServer& server, Unit& unit) {
        server.answer = without_length(kMild);
        unit.go_on(1'000);
        CHECK(unit.outside_c() == -3.5F);
        CHECK(server.requests.size() == 1);
    });
}

TEST_CASE("without a usable answer there is no temperature, and nobody waits for it") {
    HttpServer::Answer refused;
    refused.is_there = false;
    HttpServer::Answer silent;
    silent.closes = false;
    HttpServer::Answer slow_to_connect = HttpServer::with(200, kMild);
    slow_to_connect.connects_after_ms = 60'000;
    HttpServer::Answer broken = HttpServer::with(200, kMild);
    broken.pieces.front().bytes.resize(broken.pieces.front().bytes.size() - 9);
    HttpServer::Answer half_silent = broken;
    half_silent.closes = false;
    HttpServer::Answer endless = HttpServer::with(200, kMild);
    endless.pieces.front().bytes = "HTTP/1.1 200 OK\r\n\r\n" + std::string(kMild);
    endless.repeated = std::string(100, ' ');
    HttpServer::Answer endless_head;
    endless_head.repeated = "X-Header: x\r\n";
    endless_head.repeats_every_ms = 1'000;
    endless_head.pieces.push_back({.after_ms = 0, .bytes = "HTTP/1.1 200 OK\r\n"});
    HttpServer::Answer endless_line = endless_head;
    endless_line.repeated = "x";
    HttpServer::Answer huge_head = endless_head;
    for (std::string& text = huge_head.repeated; text.size() < 50'000;) {
        text += text;  // comes in one piece
    }
    HttpServer::Answer no_length = without_length(kMild.substr(0, kMild.size() - 9));
    HttpServer::Answer drop_by_drop = in_pieces(HttpServer::with(200, kMild).pieces.front().bytes, 1'000);
    HttpServer::Answer elsewhere = HttpServer::with(301, kMild);
    const std::pair<const char*, HttpServer::Answer> answers[] = {
        {"nobody there", refused},
        {"connects after a minute", slow_to_connect},
        {"says nothing", silent},
        {"breaks off", broken},
        {"stops in the middle", half_silent},
        {"never ends", endless},
        {"head never ends", endless_head},
        {"a line of the head never ends", endless_line},
        {"huge head", huge_head},
        {"breaks off without having told its length", no_length},
        {"a byte a second", drop_by_drop},
        {"sent elsewhere", elsewhere},
        {"wrong key", HttpServer::with(401, R"({"cod":401,"message":"Invalid API key."})")},
        {"used up", HttpServer::with(429, R"({"cod":429,"message":"limit"})")},
        {"no JSON", HttpServer::with(200, "<html>Log in to this Wi-Fi</html>")},
        {"empty", HttpServer::with(200, "")},
        {"half a value", HttpServer::with(200, R"({"main":{"temp":-3.5}})")},
        {"impossible", HttpServer::with(200, R"({"main":{"temp":-273.1,"feels_like":0}})")},
    };
    for (const auto& [name, answer] : answers) {
        CAPTURE(name);
        run([&](HttpServer& server, Unit& unit) {
            server.answer = answer;
            unit.go_on(5 * kMinuteMs);
            CHECK(std::isnan(unit.outside_c()));
            CHECK(server.hosts.size() >= 10);  // every try has an end: 25 s at most, then 6 s of rest
            CHECK(server.hosts.size() <= 51);
            CHECK(unit.page_has(R"("openWeatherMapConnected":false)"));
            const std::size_t early = server.hosts.size();
            unit.go_on(10 * kMinuteMs);
            CHECK(server.hosts.size() - early <= 11);  // later once a minute

            server.answer = HttpServer::with(200, kCold);
            unit.go_on(2 * kMinuteMs);
            CHECK(unit.outside_c() == -12.0F);
        });
    }
}

TEST_CASE("a service that fails: its last value has an age limit, the curve goes on, and it comes back (B06, B11)") {
    run([](HttpServer& server, Unit& unit) {
        unit.go_on(1'000);
        REQUIRE(unit.curve().origin == CurveOutside::Origin::Live);
        server.answer = HttpServer::with(500, "");
        unit.go_on(14 * kMinuteMs);
        CHECK(unit.outside_c() == -3.5F);
        unit.go_on(2 * kMinuteMs);  // 900 s after the last value
        CHECK(std::isnan(unit.outside_c()));
        CHECK(unit.page_has(R"("openWeatherMapConnected":false)"));
        CHECK(unit.page_has(R"("curveOutsideState":"last")"));
        CHECK(unit.curve().value_c == -3.5F);
        unit.go_on(13U * 60U * kMinuteMs);
        CHECK(unit.page_has(R"("curveOutsideState":"assumed")"));
        CHECK(unit.curve().value_c == 0.0F);
        server.answer = HttpServer::with(200, kCold);
        unit.go_on(kMinuteMs + 1'000);
        CHECK(unit.outside_c() == -12.0F);
        CHECK(unit.page_has(R"("curveOutsideState":"live")"));
    });
}

TEST_CASE("during an update of either chip no weather service is asked, and a request under way ends") {
    for (const LockHolder holder : {LockHolder::File, LockHolder::Stm32, LockHolder::GoingBack}) {
        run([&](HttpServer& server, Unit& unit) {
            server.answer.closes = false;
            server.answer.pieces.front().after_ms = 4'000;
            unit.go_on(1'000);
            CHECK(server.open_connections == 1);
            REQUIRE(unit.lock().try_take(holder));
            unit.go_on(300);
            CHECK(server.open_connections == 0);
            CHECK(std::isnan(unit.outside_c()));
            unit.go_on(5 * kMinuteMs);
            CHECK(server.hosts.size() == 1);
            unit.lock().release(holder);
            server.answer = HttpServer::with(200, kMild);
            unit.go_on(kMinuteMs);
            CHECK(unit.outside_c() == -3.5F);
        });
    }
}

TEST_CASE("an update that begins in the moment of a request, or while the connection is being made") {
    for (const LockHolder holder : {LockHolder::File, LockHolder::Stm32}) {
        for (const std::uint32_t connects_after_ms : {0U, 3'000U}) {
            run([&](HttpServer& server, Unit& unit) {
                server.answer.connects_after_ms = connects_after_ms;
                server.answer.pieces.front().after_ms = 100;
                unit.go_on(50);  // one pass: the request goes out
                REQUIRE(server.hosts.size() == 1);
                REQUIRE(unit.lock().try_take(holder));
                unit.go_on(connects_after_ms + 300);
                CHECK(server.open_connections == 0);
                CHECK(server.hosts.size() == 1);
                CHECK(server.requests.size() == (connects_after_ms == 0 ? 1 : 0));  // else key and place were sent
                CHECK(std::isnan(unit.outside_c()));
                unit.lock().release(holder);
            });
        }
    }
    run([](HttpServer& server, Unit& unit) {
        REQUIRE(unit.lock().try_take(LockHolder::File));  // before the first pass
        unit.go_on(kMinuteMs);
        CHECK(server.hosts.empty());
        unit.lock().release(LockHolder::File);
        unit.go_on(1'000);
        CHECK(unit.outside_c() == -3.5F);
    });
}

TEST_CASE("the Wi-Fi goes away during a request") {
    run([](HttpServer& server, Unit& unit) {
        server.answer.pieces.front().after_ms = 4'000;
        unit.go_on(1'000);
        unit.has_network = false;
        unit.go_on(300);
        CHECK(server.open_connections == 0);
        unit.go_on(10 * kMinuteMs);
        CHECK(server.hosts.size() == 1);
        unit.has_network = true;
        unit.go_on(kMinuteMs + 5'000);
        CHECK(unit.outside_c() == -3.5F);
    });
}

TEST_CASE("another source or another place during a request: the late answer counts for nobody") {
    run([](HttpServer& server, Unit& unit) {
        server.answer.pieces.front().after_ms = 4'000;
        unit.go_on(1'000);
        unit.values().set<Id::LocationLat>(-1.25F);
        server.answer = HttpServer::with(200, kCold);
        unit.go_on(3'500);
        CHECK(server.hosts.size() == 2);
        CHECK(unit.outside_c() == -12.0F);
        CHECK(server.requests.back().find("lat=-1.250000&") != std::string::npos);
    });
}
