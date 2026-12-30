#include "ot3/mqtt_broker.h"

#include <doctest/doctest.h>

#include <array>
#include <cstdint>
#include <span>
#include <string_view>

namespace {

using namespace ot3::mqtt;
using ot3::settings::Id;
using ot3::settings::Settings;

TEST_CASE("the address of the broker") {
    Settings settings;
    std::array<char, 100> buffer{};
    CHECK(is_off(settings));
    REQUIRE(settings.set(Id::MqttIp, std::string_view("192.168.1.10")));
    settings.set<Id::MqttPort>(1883);
    CHECK_FALSE(is_off(settings));
    CHECK(write_address(settings, buffer) == "mqtt://192.168.1.10:1883");
    settings.set<Id::MqttUseTls>(true);
    CHECK(write_address(settings, buffer) == "mqtts://192.168.1.10:1883");
    CHECK_FALSE(write_address(settings, std::span(buffer).first(24)).has_value());
}

TEST_CASE("blanks around user and password do not count") {
    Settings settings;
    REQUIRE(settings.set(Id::MqttUser, std::string_view(" user \t")));
    REQUIRE(settings.set(Id::MqttPass, std::string_view("\n pass word ")));
    CHECK(login_of(settings).user == "user");
    CHECK(login_of(settings).password == "pass word");
}

TEST_CASE("the first connection is made at once, the next one 10 s after a failure") {
    Reconnection reconnection;
    CHECK(reconnection.is_due(0));
    reconnection.failed(1000);
    CHECK_FALSE(reconnection.is_due(10'999));
    CHECK(reconnection.is_due(11'000));
    CHECK(reconnection.is_due(11'001));
}

TEST_CASE("after a refused login the pause doubles up to 16 minutes") {
    Reconnection reconnection;
    std::uint32_t now_ms = 0xFFFF0000;  // the counter wraps in the first pause
    for (const std::uint32_t pause_s : {30U, 60U, 120U, 240U, 480U, 960U, 960U, 960U}) {
        INFO(pause_s);
        reconnection.refused(now_ms);
        CHECK_FALSE(reconnection.is_due(now_ms + (pause_s * 1000) - 1));
        now_ms += pause_s * 1000;
        CHECK(reconnection.is_due(now_ms));
    }
    reconnection.connected();
    reconnection.refused(now_ms);
    CHECK(reconnection.is_due(now_ms + 30'000));
}

TEST_CASE("a lost connection between two refusals does not shorten the pause") {
    Reconnection reconnection;
    reconnection.refused(0);
    reconnection.failed(30'000);
    CHECK(reconnection.is_due(40'000));
    reconnection.refused(40'000);
    CHECK_FALSE(reconnection.is_due(99'999));
    CHECK(reconnection.is_due(100'000));
}

TEST_CASE("changed access data are tried after the first pause, and the refusals count from the start") {
    Reconnection reconnection;
    reconnection.refused(0);
    reconnection.refused(30'000);
    reconnection.begin(30'001, false);
    CHECK_FALSE(reconnection.is_due(30'500));
    CHECK(reconnection.is_due(30'501));
    reconnection.refused(30'501);
    CHECK_FALSE(reconnection.is_due(60'500));
    CHECK(reconnection.is_due(60'501));
}

TEST_CASE("after the start the first connection waits a moment, with TLS 4 s") {
    constexpr std::uint32_t kStartMs = 0xFFFFFFF0;  // the counter wraps in the pause
    Reconnection reconnection;
    reconnection.begin(kStartMs, false);
    CHECK_FALSE(reconnection.is_due(kStartMs));
    CHECK_FALSE(reconnection.is_due(kStartMs + 499));
    CHECK(reconnection.is_due(kStartMs + 500));
    reconnection.begin(kStartMs, true);
    CHECK_FALSE(reconnection.is_due(kStartMs + 3999));
    CHECK(reconnection.is_due(kStartMs + 4000));
}

TEST_CASE("each kind of fault has its text") {
    CHECK(fault_text(ConnectionFault::Unknown, 0) == "Disconnected");
    CHECK(fault_text(ConnectionFault::Transport, 0) == "TCP/TLS transport error");
    CHECK(fault_text(ConnectionFault::Refused, 3) == "Connection refused");
    CHECK(fault_text(ConnectionFault::Refused, 4) == "Bad username or password (CONNACK 4 BAD_USERNAME)");
    CHECK(fault_text(ConnectionFault::Refused, 5) == "Bad username or password (CONNACK 5 NOT_AUTHORIZED)");
    CHECK(fault_text(ConnectionFault::Other, 4) == "MQTT error");
}

TEST_CASE("a pause that is over stays over when the millisecond counter wraps") {
    Reconnection reconnection;
    reconnection.failed(1000);
    CHECK(reconnection.is_due(11'000));
    CHECK(reconnection.is_due(1500));
}

}  // namespace
