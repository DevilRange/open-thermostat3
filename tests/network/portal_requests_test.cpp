#include "portal_requests.h"

#include <doctest/doctest.h>

#include <array>
#include <string>

#include "json.h"

namespace {

using ot3::json::Value;
using ot3::network::ConnectionState;
using ot3::network::CredentialsRequest;
using ot3::network::read_credentials;

template <typename Write>
std::string written(const Write& write) {
    std::array<char, 4096> buffer{};
    ot3::network::JsonPrinter json(buffer);
    write(json);
    REQUIRE(json.result().has_value());
    return std::string(*json.result());
}

std::string repeated(std::string_view piece, int count) {
    std::string text;
    for (int i = 0; i < count; ++i) {
        text += piece;
    }
    return text;
}

TEST_CASE("the set-up page sends name and password") {
    const CredentialsRequest request = read_credentials(R"({"ssid":"Caf\u00e9 \"1\"","password":" pass word "})");
    CHECK(request.complaint.empty());
    CHECK(request.credentials.name.view() == "Caf\xc3\xa9 \"1\"");
    CHECK(request.credentials.password.view() == " pass word ");
    CHECK(read_credentials(R"({"ssid":"open"})").credentials.password.view().empty());
}

TEST_CASE("a name of 32 bytes and a password of 64 characters fit, also written as escapes") {
    const std::string longest =
        R"({"ssid":")" + repeated(R"(\u0061)", 32) + R"(","password":")" + repeated(R"(\u0062)", 64) + "\"}";
    const CredentialsRequest request = read_credentials(longest);
    CHECK(request.complaint.empty());
    CHECK(request.credentials.name.view() == std::string(32, 'a'));
    CHECK(request.credentials.password.view() == std::string(64, 'b'));
}

TEST_CASE("credentials that cannot be tried") {
    const auto complaint = [](const std::string& body) { return read_credentials(body).complaint; };
    CHECK(complaint("") == "empty body");
    CHECK(complaint(std::string(769, ' ')) == "body too large");
    CHECK(complaint("{}") == "missing ssid");
    CHECK(complaint(R"({"ssid":"","password":"x"})") == "missing ssid");
    CHECK(complaint(R"({"ssid":5})") == "missing ssid");
    CHECK(complaint(R"({"ssid":"home","password":"x")") == "the request is incomplete");
    CHECK(complaint(R"({"ssid":")" + std::string(33, 'a') + "\"}") == "the network name is too long");
    CHECK(complaint(R"({"ssid":"a","password":")" + std::string(65, 'a') + "\"}") == "the password is too long");
}

TEST_CASE("the answers of the set-up page") {
    using ot3::json::parse;
    const Value good = parse(written([](auto& json) { ot3::network::write_credentials_answer(json, ""); }));
    CHECK(good["success"].number() == 1);
    CHECK_FALSE(good.has("error"));
    const Value bad = parse(written([](auto& json) { ot3::network::write_credentials_answer(json, "missing ssid"); }));
    CHECK(bad["success"].number() == 0);
    CHECK(bad["error"].text() == "missing ssid");

    CHECK(parse(written([](auto& json) { ot3::network::write_networks(json, {}); })).size() == 0);
    std::array<ot3::network::SeenNetwork, 2> found = {{{.signal_dbm = -70, .security = 3}, {.signal_dbm = -80}}};
    found[0].name.add("<b>\"x\"</b>");
    found[1].name.add("open");
    const Value networks = parse(written([&found](auto& json) { ot3::network::write_networks(json, found); }));
    REQUIRE(networks.size() == 2);
    CHECK(networks[0]["ssid"].text() == "<b>\"x\"</b>");
    CHECK(networks[0]["rssi"].number() == -70);
    CHECK(networks[0]["auth"].number() == 3);
    CHECK(networks[1]["ssid"].text() == "open");
}

TEST_CASE("the state of the connection") {
    using ot3::json::parse;
    const auto answer = [](const ConnectionState& state) {
        return parse(written([&state](auto& json) { ot3::network::write_connection_state(json, state); }));
    };
    const Value idle = answer({.host_name = "diyless-thermostat-d3e4f5"});
    CHECK(idle["state"].text() == "idle");
    CHECK(idle["host"].text() == "diyless-thermostat-d3e4f5.local");
    CHECK_FALSE(idle.has("ip"));
    CHECK(answer({.step = ConnectionState::Step::Connecting})["state"].text() == "connecting");
    const Value connected = answer({.step = ConnectionState::Step::Connected, .address = "192.0.2.23"});
    CHECK(connected["state"].text() == "connected");
    CHECK(connected["ip"].text() == "192.0.2.23");
    const Value failed = answer({.step = ConnectionState::Step::Failed, .reason = "Incorrect password"});
    CHECK(failed["state"].text() == "failed");
    CHECK(failed["reason"].text() == "Incorrect password");
}

TEST_CASE("B144: the set-up page hears in every state that the storage is closed") {
    using Step = ConnectionState::Step;
    for (const Step step : {Step::Idle, Step::Connecting, Step::Connected, Step::Failed}) {
        const auto answer = [step](bool storage_works) {
            return ot3::json::parse(written([step, storage_works](auto& json) {
                ot3::network::write_connection_state(json, {.step = step, .storage_works = storage_works});
            }));
        };
        CHECK(answer(false)["nvsStatus"].text() == "FAILED");
        CHECK_FALSE(answer(true).has("nvsStatus"));
    }
}

}  // namespace
