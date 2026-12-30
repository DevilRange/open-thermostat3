#include <doctest/doctest.h>

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "json.h"
#include "mqtt_session_bench.h"
#include "ot3/storage.h"

namespace {

using namespace ot3::mqtt;
using ot3::link::TrafficEntry;
using ot3::settings::Id;
using Bench = ot3::test::SessionBench;
using ot3::test::Sent;

TEST_CASE("nothing is sent before the connection stands and after it is lost") {
    Bench bench;
    CHECK_FALSE(bench.sends_state());
    CHECK(bench.broker.sent.empty());
    bench.session.connected(bench.settings, bench.broker);
    CHECK(bench.broker.sent.empty());
    CHECK(bench.sends_state());
    CHECK(bench.broker.sent.size() == 77);
    bench.session.disconnected();
    CHECK_FALSE(bench.sends_state(60'000));
    CHECK(bench.broker.sent.empty());
}

TEST_CASE("the first pass sends everything, old entities are removed before new ones come") {
    Bench bench;
    bench.session.connected(bench.settings, bench.broker);
    CHECK(bench.sends_state());
    CHECK(bench.discovery() == 74);
    CHECK(bench.state() == 1);
    CHECK(bench.schedule() == 1);
    CHECK(bench.availability() == 1);
    for (std::size_t i = 0; i < bench.broker.sent.size(); ++i) {
        const Sent& message = bench.broker.sent[i];
        INFO(message.topic);
        CHECK(message.payload.empty() == (i < kWithdrawals));
        CHECK(message.retained == (i < kWithdrawals + kAnnouncements));
    }
    CHECK(bench.outbox.too_long() == 0);
    CHECK(bench.outbox.refused() == 0);
}

TEST_CASE("the state comes in every period, the availability in every second one") {
    Bench bench;
    bench.settings.set<Id::HaStatePeriod>(10);
    bench.session.connected(bench.settings, bench.broker);
    (void)bench.pass();
    CHECK_FALSE(bench.sends_state(9'999));
    CHECK(bench.broker.sent.empty());
    CHECK(bench.sends_state(1));
    CHECK(bench.state() == 1);
    CHECK(bench.broker.sent.size() == 1);
    CHECK_FALSE(bench.sends_state(9'999));
    CHECK(bench.sends_state(1));
    CHECK(bench.availability() == 1);
    CHECK(bench.broker.sent.size() == 2);
}

TEST_CASE("the restart is told in one state message only") {
    Bench bench;
    bench.session.connected(bench.settings, bench.broker);
    (void)bench.pass();
    CHECK(ot3::json::parse(bench.payload("/thermostat/properties")).has("BoardReset"));
    (void)bench.pass(60'000);
    CHECK_FALSE(ot3::json::parse(bench.payload("/thermostat/properties")).has("BoardReset"));
}

TEST_CASE("the restart is told again if the message did not go out") {
    Bench bench;
    bench.session.connected(bench.settings, bench.broker);
    bench.broker.accepts = false;
    (void)bench.pass();
    CHECK(bench.outbox.refused() == 77);
    bench.broker.accepts = true;
    (void)bench.pass(60'000);
    CHECK(ot3::json::parse(bench.payload("/thermostat/properties")).has("BoardReset"));
    CHECK(bench.outbox.refused() == 77);
}

TEST_CASE("a changed setting announces everything again and starts the periods anew") {
    Bench bench;
    bench.settings.set<Id::HaStatePeriod>(10);
    bench.session.connected(bench.settings, bench.broker);
    (void)bench.pass();
    (void)bench.pass(4'000);
    bench.settings.set<Id::RoomSp>(19.0F);
    CHECK(bench.sends_state());
    CHECK(bench.discovery() == 74);
    CHECK(bench.state() == 1);
    CHECK(bench.availability() == 1);
    CHECK(bench.schedule() == 0);
    CHECK_FALSE(bench.sends_state(9'999));
    CHECK(bench.sends_state(1));
    CHECK(bench.discovery() == 0);
}

TEST_CASE("the schedule is sent when its switch changes") {
    Bench bench;
    bench.session.connected(bench.settings, bench.broker);
    (void)bench.pass();
    bench.settings.set<Id::ScheduleEn>(true);
    (void)bench.pass();
    CHECK(bench.payload("/schedule") == R"({"skd_en":true,"skd":{}})");
    REQUIRE(bench.settings.set(Id::Schedule, std::string_view(R"({"mo":[]})")));
    (void)bench.pass();
    CHECK(bench.schedule() == 0);
}

TEST_CASE("a changed availability is told at once") {
    Bench bench;
    bench.settings.set<Id::HaStatePeriod>(10);
    bench.session.connected(bench.settings, bench.broker);
    (void)bench.pass();
    bench.live.boiler_lost = true;
    CHECK_FALSE(bench.sends_state());
    CHECK(bench.broker.sent.size() == 1);
    CHECK(ot3::json::parse(bench.payload("/avail"))["ot"].text() == "offline");
    CHECK_FALSE(bench.sends_state());
    CHECK(bench.broker.sent.empty());
}

TEST_CASE("after a lost connection nothing is announced again, but a change in between is made up for") {
    Bench bench;
    bench.session.connected(bench.settings, bench.broker);
    (void)bench.pass();
    bench.session.disconnected();
    bench.session.connected(bench.settings, bench.broker);
    (void)bench.pass();
    CHECK(bench.broker.sent.empty());
    bench.session.disconnected();
    bench.settings.set<Id::RoomSp>(19.0F);
    (void)bench.pass();
    bench.session.connected(bench.settings, bench.broker);
    (void)bench.pass();
    CHECK(bench.discovery() == 74);
}

TEST_CASE("the OpenTherm log goes with the state message") {
    Bench bench;
    const std::array<TrafficEntry, 1> log = {{{.time_ms = 1, .word = 0x80190000, .from_boiler = true}}};
    bench.settings.set<Id::HaStatePeriod>(10);
    bench.settings.set<Id::OtMqttOut>(std::uint8_t{1});
    bench.session.connected(bench.settings, bench.broker);
    CHECK(bench.pass(kPassMs, log));
    CHECK(bench.payload("/otlog") == "B80190000");
    CHECK_FALSE(bench.pass(kPassMs, log));
    CHECK(bench.count("/otlog") == 0);
    CHECK(bench.sends_state(10'000));
    CHECK(bench.count("/otlog") == 0);  // no entries
    bench.settings.set<Id::OtMqttOut>(std::uint8_t{0});
    CHECK_FALSE(bench.pass(kPassMs, log));
    CHECK(bench.count("/otlog") == 0);
}

TEST_CASE("messages that do not fit are counted and not sent") {
    Bench bench;
    std::array<char, 700> small{};
    Outbox outbox(bench.broker, small);
    const std::vector<TrafficEntry> log(100, {.time_ms = 1, .word = 0x80190000, .from_boiler = true});
    bench.settings.set<Id::OtMqttOut>(std::uint8_t{1});
    bench.session.connected(bench.settings, bench.broker);
    (void)bench.session.pass(0, bench.settings, bench.live, log, outbox);
    CHECK(bench.state() == 0);
    CHECK(bench.availability() == 1);
    CHECK(bench.count("/otlog") == 0);
    CHECK(outbox.too_long() >= 3 + 2);  // the climates, the state, the log
    CHECK(bench.broker.too_long.size() == outbox.too_long());
    CHECK(bench.broker.too_long.back() == "diyless_thermostat_010203040506/otlog");
    CHECK(bench.broker.sent.size() + outbox.too_long() == 78);
}

TEST_CASE("other topics are announced at once, and the connection is broken once to subscribe to them") {
    Bench bench;
    CHECK_FALSE(bench.session.must_reconnect(bench.settings));
    bench.session.connected(bench.settings, bench.broker);
    CHECK(bench.broker.subscribed ==
          std::vector<std::string>{"diyless_thermostat_010203040506/cmnd/#", "diyless_thermostat_010203040506/iterm"});
    (void)bench.pass();
    CHECK_FALSE(bench.session.must_reconnect(bench.settings));

    bench.settings.set<Id::MqttIdTopics>(false);
    (void)bench.pass();
    CHECK(bench.discovery() == 74);
    CHECK(bench.broker.sent.back().topic == "diyless_thermostat/avail");
    CHECK(bench.broker.subscribed.size() == 2);
    CHECK(bench.session.must_reconnect(bench.settings));
    bench.session.disconnected();
    CHECK_FALSE(bench.session.must_reconnect(bench.settings));

    bench.session.connected(bench.settings, bench.broker);
    CHECK_FALSE(bench.session.must_reconnect(bench.settings));
    REQUIRE(bench.broker.subscribed.size() == 4);
    CHECK(bench.broker.subscribed[2] == "diyless_thermostat/cmnd/#");
    CHECK(bench.broker.subscribed[3] == "diyless_thermostat_010203040506/iterm");
    (void)bench.pass();
    CHECK(bench.broker.sent.empty());
}

TEST_CASE("if the connection breaks before the other topics were announced, they are announced after the next one") {
    Bench bench;
    bench.session.connected(bench.settings, bench.broker);
    (void)bench.pass();
    bench.settings.set<Id::MqttIdTopics>(false);
    REQUIRE(bench.session.must_reconnect(bench.settings));
    bench.session.disconnected();
    (void)bench.pass();
    CHECK(bench.broker.sent.empty());
    bench.session.connected(bench.settings, bench.broker);
    (void)bench.pass();
    CHECK(bench.discovery() == 74);
    CHECK(bench.payload("/ch_auto/config").find("diyless_thermostat_010203040506/cmnd") == std::string::npos);
}

TEST_CASE("with the period 0 the state is only sent when it reads differently, at the latest after 30 s") {
    Bench bench;
    bench.settings.set<Id::HaStatePeriod>(0);
    bench.session.connected(bench.settings, bench.broker);
    const auto pass_at = [&bench](std::uint32_t now_ms) {
        bench.now_ms = now_ms;
        (void)bench.pass(0);
        return bench.state();
    };
    CHECK(pass_at(1000) == 1);
    CHECK(pass_at(1250) == 1);  // without the word of the restart
    CHECK(pass_at(1500) == 0);
    CHECK(bench.availability() == 1);
    bench.live.boiler.flame = !bench.live.boiler.flame;
    CHECK(pass_at(1750) == 1);
    bench.settings.set<Id::HaStatePeriod>(0);
    bench.settings.set<Id::RoomSpStep>(0.1F);  // not in the state
    CHECK(pass_at(1999) == 1);
    CHECK(pass_at(2000) == 1);  // the uptime
    CHECK(pass_at(2250) == 0);
    const auto same_uptime = [&bench](std::uint32_t now_ms) {
        bench.broker.sent.clear();
        (void)bench.session.pass(now_ms, bench.settings, bench.live, {}, bench.outbox);
        return bench.state();
    };
    CHECK(same_uptime(31'999) == 0);
    CHECK(same_uptime(32'000) == 1);
}

TEST_CASE("the log waits while the state is left out") {
    Bench bench;
    const std::array<TrafficEntry, 1> log = {{{.time_ms = 1, .word = 0x80190000, .from_boiler = true}}};
    bench.settings.set<Id::HaStatePeriod>(0);
    bench.settings.set<Id::OtMqttOut>(std::uint8_t{1});
    bench.session.connected(bench.settings, bench.broker);
    bench.now_ms = 1000;
    (void)bench.pass();
    (void)bench.pass();
    CHECK_FALSE(bench.pass(kPassMs, log));
    CHECK(bench.count("/otlog") == 0);
    CHECK(bench.pass(kPassMs, log));  // the uptime has changed
    CHECK(bench.count("/otlog") == 1);
}

TEST_CASE("every schedule that can be stored fits in the buffer") {
    Bench bench;
    const std::size_t frame = std::string_view(R"({"mo":""})").size();
    const std::string longest = R"({"mo":")" + std::string(ot3::Storage::kLongestText - frame, 'x') + R"("})";
    REQUIRE(bench.settings.set(Id::Schedule, longest));
    bench.session.connected(bench.settings, bench.broker);
    (void)bench.pass();
    CHECK(bench.payload("/properties/schedule").find(longest) != std::string::npos);
    CHECK(bench.broker.too_long.empty());
}

TEST_CASE("words that were collected before the log was switched on are kept for it") {
    Bench bench;
    const std::array<TrafficEntry, 1> log = {{{.time_ms = 1, .word = 0x80190000, .from_boiler = true}}};
    bench.settings.set<Id::OtMqttOut>(std::uint8_t{5});
    bench.session.connected(bench.settings, bench.broker);
    CHECK_FALSE(bench.pass(kPassMs, log));
    CHECK(bench.state() == 1);
    CHECK(bench.count("/otlog") == 0);
    bench.settings.set<Id::OtMqttOut>(std::uint8_t{1});
    CHECK(bench.pass(kPassMs, log));
    CHECK(bench.count("/otlog") == 1);
}

TEST_CASE("the integral is retained under the topic with the ID") {
    Bench bench;
    bench.settings.set<Id::MqttIdTopics>(false);
    CHECK(bench.session.send_integral("41.5", bench.outbox));
    REQUIRE(bench.broker.sent.size() == 1);
    CHECK(bench.broker.sent[0].topic == "diyless_thermostat_010203040506/iterm");
    CHECK(bench.broker.sent[0].payload == "41.5");
    CHECK(bench.broker.sent[0].retained);
    bench.broker.accepts = false;
    CHECK_FALSE(bench.session.send_integral("41.5", bench.outbox));
}

}  // namespace
