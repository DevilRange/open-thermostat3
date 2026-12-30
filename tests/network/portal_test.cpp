#include "portal.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <string>
#include <string_view>

#include "json.h"
#include "printed_text.h"
#include "radio_double.h"
#include "web_unit.h"

namespace {

using ot3::json::parse;
using ot3::json::Value;
using ot3::network::Answer;
using ot3::network::ContentType;
using ot3::network::Method;
using ot3::network::Portal;
using ot3::network::Request;
using ot3::network::SeenNetwork;
using Kind = ot3::network::RadioEvent::Kind;

/// A phone in the open network of a new unit.
struct PortalBench {
    PortalBench() {
        wifi.start(unit.pass_ms);
        tell({.kind = Kind::Started});
    }
    void tell(const ot3::network::RadioEvent& event) {
        radio.event = event;
        wifi.pass(unit.pass_ms);
    }
    void wait(std::uint32_t duration_ms) {
        unit.pass_ms += duration_ms;
        wifi.pass(unit.pass_ms);
    }
    void connect() {
        tell({.kind = Kind::Linked});
        tell({.kind = Kind::Addressed, .address = {192, 0, 2, 7}});
    }
    std::optional<Answer> try_get(std::string_view path) { return portal.answer({.path = path}); }
    Answer get(std::string_view path) {
        const std::optional<Answer> answer = try_get(path);
        REQUIRE(answer.has_value());
        return *answer;
    }
    Value post(std::string_view path, std::string_view body = {}) {
        const std::optional<Answer> answer = portal.answer({.method = Method::Post, .path = path, .body = body});
        REQUIRE(answer.has_value());
        CHECK(answer->status == 200);
        CHECK(answer->type == ContentType::Json);
        return parse(answer->text);
    }
    Value status() { return parse(get("/api/status").text); }

    ot3::test::TestUnit unit{ot3::Deviations{}};
    ot3::test::TestRadio radio;
    ot3::network::WifiPart wifi{radio, ot3::network::names_of({0xA0, 0xB1, 0xC2, 0x0D, 0xEE, 0x7F})};
    std::array<char, 4096> buffer{};
    Portal portal{unit, wifi, buffer};
};

SeenNetwork seen(std::string_view name) {
    SeenNetwork network{.signal_dbm = -48, .security = 3};
    network.name.add(name);
    return network;
}

TEST_CASE("the way of the set-up page: search, wrong password, right one, done") {
    PortalBench bench;
    CHECK(bench.status()["state"].text() == "idle");
    CHECK(bench.status()["host"].text() == "diyless-thermostat-0dee7f.local");

    bench.radio.around = {seen("Home")};
    CHECK_FALSE(bench.try_get("/api/scan").has_value());
    CHECK_FALSE(bench.try_get("/api/scan").has_value());
    bench.tell({.kind = Kind::SearchEnded, .worked = true});
    const Value found = parse(bench.get("/api/scan").text);
    REQUIRE(found.size() == 1);
    CHECK(found[0]["ssid"].text() == "Home");

    CHECK(bench.post("/api/configure", R"({"ssid":"Home","password":"wrong-one"})")["success"].number() == 1);
    CHECK(bench.status()["state"].text() == "connecting");
    bench.tell({.kind = Kind::LinkLost, .reason = 15});
    CHECK(bench.status()["state"].text() == "failed");
    CHECK(bench.status()["reason"].text() == "Incorrect password");

    CHECK(bench.post("/api/configure", R"({"ssid":"Home","password":"right-one"})")["success"].number() == 1);
    bench.connect();
    CHECK(bench.status()["state"].text() == "connected");
    CHECK(bench.status()["ip"].text() == "192.0.2.7");
    CHECK(bench.radio.flash->password.view() == "right-one");
    CHECK(bench.wifi.is_from_setup({192, 168, 4, 1}));
    CHECK_FALSE(bench.wifi.is_from_setup({192, 0, 2, 7}));  // who comes through the router gets the real pages
    static_cast<void>(bench.post("/api/done"));
    bench.wait(1000);
    CHECK_FALSE(bench.wifi.is_from_setup({192, 168, 4, 1}));
    CHECK(bench.unit.restart_after_ms == 0);
}

TEST_CASE("the set-up page writes and answers no password: a wrong one, refused ones, and one that is stored") {
    ot3::test::PrintedText log;
    std::string all;
    {
        PortalBench bench;
        const auto send = [&](std::string_view body) {
            const Request request{.method = Method::Post, .path = "/api/configure", .body = body};
            all += bench.portal.answer(request).value().text;
            all += bench.get("/api/status").text;
        };
        send(R"({"ssid":"Home","password":"Xq7wrong"})");
        bench.tell({.kind = Kind::LinkLost, .reason = 15});
        send(R"({"ssid":"Home","password":"Xq7cut)");
        send(R"({"password":"Xq7without a name"})");
        send(R"({"ssid":"Home","password":"Xq7right"})");
        bench.connect();
        CHECK(bench.radio.flash->password.view() == "Xq7right");
    }
    all += log.end();
    CAPTURE(all);
    CHECK(all.find("Incorrect password") != std::string::npos);
    CHECK(all.find("missing ssid") != std::string::npos);
    CHECK(all.find("Xq7") == std::string::npos);
}

TEST_CASE("phones are led to the page; after the connection they are told to ask again") {
    PortalBench bench;
    for (const char* path : {"/generate_204", "/hotspot-detect.html", "/heating", "/config-state", "/login"}) {
        CAPTURE(path);
        const Answer answer = bench.get(path);
        CHECK(answer.status == 302);
        CHECK(answer.to_setup_page);
    }
    CHECK(bench.get("/connecttest.txt").text == "Microsoft NCSI");
    static_cast<void>(bench.post("/api/configure", R"({"ssid":"Home","password":"right-one"})"));
    bench.connect();
    CHECK(bench.get("/generate_204").status == 302);
    CHECK(bench.get("/hotspot-detect.html").status == 503);
    CHECK(bench.get("/hotspot-detect.html").retry_after_s == 10);
}

TEST_CASE("the open network reaches nothing but the set-up page") {
    PortalBench bench;
    for (const char* path : {"/save-config", "/restart", "/api/set", "/unknown"}) {
        const auto answer = bench.portal.answer({.method = Method::Post, .path = path, .body = "{}"});
        REQUIRE(answer.has_value());
        CHECK(answer->status == 404);
    }
    CHECK(bench.unit.jobs == 0);
    CHECK(Portal::is_file({.path = "/"}));
    CHECK(Portal::is_file({.path = "/favicon.ico"}));
    CHECK_FALSE(Portal::is_file({.path = "/login"}));
    CHECK_FALSE(Portal::is_file({.path = "/heating"}));
}

TEST_CASE("bad data, a search that is refused, and a main loop without time") {
    PortalBench bench;
    const Request configure{.method = Method::Post, .path = "/api/configure"};
    CHECK(parse(bench.portal.refuse_early(configure, 769)->text)["error"].text() == "body too large");
    CHECK_FALSE(bench.portal.refuse_early(configure, 768).has_value());
    CHECK_FALSE(Portal::reads_body({.method = Method::Post, .path = "/save-config"}));
    CHECK(bench.post("/api/configure", "{}")["error"].text() == "missing ssid");
    bench.radio.searches = false;
    CHECK(bench.get("/api/scan").status == 503);
    CHECK(bench.get("/api/scan").text == "[]");
    bench.radio.searches = true;
    CHECK_FALSE(bench.try_get("/api/scan").has_value());
    bench.wait(8000);  // no result
    CHECK(bench.get("/api/scan").status == 503);
    bench.unit.is_busy = true;
    CHECK(bench.get("/api/scan").status == 503);
    CHECK(bench.get("/api/status").status == 503);
    CHECK_FALSE(bench.post("/api/configure", R"({"ssid":"Home"})")["success"].number() == 1);
}

TEST_CASE("B144: without a storage the page is told so, and the network works all the same") {
    PortalBench bench;
    bench.unit.flash = ot3::network::Storage::NoFlash;
    bench.radio.stores = false;
    CHECK(bench.status()["nvsStatus"].text() == "FAILED");
    static_cast<void>(bench.post("/api/configure", R"({"ssid":"Home","password":"right-one"})"));
    bench.connect();
    for (int pass = 0; pass < 5; ++pass) {
        bench.wait(200);
    }
    const Value status = bench.status();
    CHECK(status["state"].text() == "connected");
    REQUIRE(status["notSaved"].size() == 1);
    CHECK(status["notSaved"][0].text() == "wifi");
}

TEST_CASE("after the restart: the stored network is tried without end, and the screen can name it") {
    PortalBench bench;
    bench.radio.flash = ot3::test::credentials("Home", "wrong-one");
    ot3::network::WifiPart again{bench.radio, bench.wifi.names()};
    again.start(bench.unit.pass_ms);
    bench.radio.event = {.kind = Kind::Started};
    ot3::network::Status status;
    for (int loss = 0; loss < 1000; ++loss) {
        bench.unit.pass_ms += 5000;
        again.pass(bench.unit.pass_ms);
        bench.radio.event = {.kind = Kind::LinkLost, .reason = 15};
    }
    again.show(status);
    CHECK(status.stored_name == "Home");
    CHECK(status.station_address.empty());
    CHECK(status.setup_address.empty());  // decision 49: only without a stored network
    CHECK(bench.unit.restart_after_ms == 0);
    CHECK(bench.unit.jobs == 0);  // no setting is touched

    bench.radio.flash = ot3::test::credentials("", "");
    ot3::network::WifiPart empty{bench.radio, bench.wifi.names()};
    empty.start(bench.unit.pass_ms);
    empty.pass(bench.unit.pass_ms);
    empty.show(status);
    CHECK(status.setup_address == "192.168.4.1");
}

TEST_CASE("what screen and pages get of the Wi-Fi") {
    PortalBench bench;
    ot3::network::Status status;
    bench.wifi.show(status);
    CHECK(status.setup_address == "192.168.4.1");
    CHECK(status.station_address.empty());
    static_cast<void>(bench.post("/api/configure", R"({"ssid":"Home","password":"right-one"})"));
    bench.connect();
    bench.radio.around = {seen("Home"), seen("Other")};
    CHECK(bench.wifi.wifi().start_search(bench.unit.pass_ms));
    bench.tell({.kind = Kind::SearchEnded, .worked = true});
    bench.wait(20'000);
    bench.wifi.show(status);
    CHECK(status.setup_address.empty());
    CHECK(status.station_address == "192.0.2.7");
    CHECK(status.stored_name == "Home");
    CHECK(status.scan == ot3::network::Status::Scan::Done);
    REQUIRE(status.found.size() == 2);
    CHECK(status.found[1] == "Other");
    ot3::network::WifiReadings readings;
    bench.wifi.read(readings);
    CHECK(readings.is_kept);
    CHECK(readings.connected);
    CHECK_FALSE(readings.in_setup);
    CHECK(readings.signal_dbm == -58);
    CHECK(readings.host_name == "diyless-thermostat-0dee7f");
}

TEST_CASE("decision 63: a name needs a password only if every router with it does") {
    PortalBench bench;
    const auto around = [&bench](std::string_view name, bool needs_password) {
        SeenNetwork network = seen(name);
        network.needs_password = needs_password;
        bench.radio.around.push_back(network);
    };
    around("Home", true);
    around("Cafe", true);
    around("", false);  // hidden, not in the list
    around("Guests", false);
    around("Cafe", false);
    around("Home", true);
    REQUIRE(bench.wifi.wifi().start_search(bench.unit.pass_ms));
    bench.tell({.kind = Kind::SearchEnded, .worked = true});
    ot3::network::Status status;
    bench.wifi.show(status);
    REQUIRE(status.found.size() == 5);
    REQUIRE(status.needs_password.size() == 5);
    const std::array<std::string_view, 5> names = {"Home", "Cafe", "Guests", "Cafe", "Home"};
    const std::array<bool, 5> marks = {true, false, false, false, true};
    CHECK(std::ranges::equal(status.found, names));
    CHECK(std::ranges::equal(status.needs_password, marks));
}

TEST_CASE("a stored name of 32 bytes goes whole to the page and to the screen") {
    const std::string name = "abcdefghijklmnopqrstuvwxyz012345";
    ot3::test::TestRadio radio;
    radio.flash = ot3::test::credentials(name, "Xq7 the password");
    ot3::network::WifiPart wifi{radio, ot3::network::names_of({0xA0, 0xB1, 0xC2, 0x0D, 0xEE, 0x7F})};
    wifi.start(5'000);
    ot3::network::WifiReadings page;
    wifi.read(page);
    CHECK(page.name == name);
    ot3::network::Status screen;
    wifi.show(screen);
    CHECK(screen.stored_name == name);
}

}  // namespace
