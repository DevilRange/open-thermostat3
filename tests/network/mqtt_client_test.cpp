// When the client connects, and with what.
#include <doctest/doctest.h>

#include <string>

#include "mqtt_client_bench.h"

namespace {

using ot3::mqtt::ConnectionFault;
using ot3::network::Hearing;
using ot3::settings::Id;
using ot3::test::Calls;
using ot3::test::FakeConnection;
using Bench = ot3::test::ClientBench;
using Step = FakeConnection::Step;

constexpr const char* kRefusedText = "Bad username or password (CONNACK 5 NOT_AUTHORIZED)";
constexpr const char* kBrokenText = "TCP/TLS transport error";

TEST_CASE("without a broker nothing happens") {
    Bench bench("");
    bench.pass_for(60'000);
    CHECK(bench.connection.calls.empty());
    CHECK_FALSE(bench.client.status().in_use);
    CHECK(bench.client.status().error.empty());
}

TEST_CASE("the first connection comes half a second after the network, with everything for the login") {
    Bench bench;
    bench.network.is_up = false;
    bench.pass_for(30'000);
    CHECK(bench.connection.calls.empty());
    CHECK(bench.client.status().in_use);
    bench.network.is_up = true;
    CHECK(bench.pass_until_call() == 750);  // the pass that sees the network, and 500 ms
    CHECK(bench.connection.calls == Calls{"begin"});
    const FakeConnection::Login& login = bench.connection.login;
    CHECK(login.address == "mqtt://192.0.2.7:1883");
    CHECK(login.client_id == "01:02:03:04:05:06");
    CHECK(login.user == "user");
    CHECK(login.password == "secret");
    CHECK(login.timeout_ms == 10'000);
    CHECK(login.will_topic == "diyless_thermostat_010203040506/avail");
    CHECK(login.will.starts_with('{'));
    CHECK(login.will.ends_with('}'));
    bench.pass_for(120'000);  // the library is at it
    CHECK(bench.connection.calls == Calls{"begin"});
}

TEST_CASE("with TLS the first connection waits for 4 s") {
    Bench bench;
    bench.house.values.set<Id::MqttUseTls>(true);
    CHECK(bench.pass_until_call() == 4250);
    CHECK(bench.connection.login.address == "mqtts://192.0.2.7:1883");
}

TEST_CASE("after a lost connection the same client connects again after 10 s") {
    Bench bench;
    bench.connect();
    bench.connection.go_down();
    CHECK(bench.client.status().error == kBrokenText);
    CHECK(bench.pass_until_call() == 10'250);
    CHECK(bench.connection.take_calls() == Calls{"again"});
    CHECK(bench.client.status().error == kBrokenText);  // until it is up
    bench.connection.go_up();
    CHECK(bench.client.status().error.empty());
    bench.connection.filters.clear();
    bench.pass();
    CHECK(bench.connection.filters.size() == 2);
}

TEST_CASE("a refused login is tried again after 30 s, and after twice as long each time") {
    Bench bench;
    bench.pass_until_call();
    for (const std::uint32_t pause_ms : {30'000U, 60'000U, 120'000U, 240'000U, 480'000U, 960'000U, 960'000U}) {
        bench.connection.go_down(ConnectionFault::Refused, 5);
        bench.connection.calls.clear();
        CHECK(bench.client.status().error == kRefusedText);
        CHECK(bench.pass_until_call() == pause_ms + 250);
        CHECK(bench.connection.calls == Calls{"again"});
    }
    bench.connection.go_up();
    bench.pass();
    bench.connection.go_down(ConnectionFault::Refused, 5);
    bench.connection.calls.clear();
    CHECK(bench.pass_until_call() == 30'250);
}

TEST_CASE("nothing is tried while there is no network") {
    Bench bench;
    bench.connect();
    bench.connection.go_down();
    bench.network = {};
    bench.pass_for(60'000);
    CHECK(bench.connection.calls.empty());
    bench.network.is_up = true;
    bench.pass();
    CHECK(bench.connection.calls == Calls{"again"});
}

void bring_to(Bench& bench, Step step) {
    bench.pass_until_call();
    if (step == Step::Up) {
        bench.connection.go_up();
    } else if (step == Step::Down) {
        bench.connection.go_down(ConnectionFault::Refused, 4);
    }
    bench.pass_for(1000);
    bench.connection.calls.clear();
}

TEST_CASE("a changed address or login ends the connection at once, and the next one comes after the first pause") {
    for (const Step step : {Step::Trying, Step::Up, Step::Down}) {
        for (const Id id : {Id::MqttIp, Id::MqttUser, Id::MqttPass}) {
            Bench bench;
            bring_to(bench, step);
            bench.set(id, "other");
            bench.pass();
            CHECK(bench.connection.take_calls() == Calls{"end"});
            CHECK(bench.pass_until_call() == 500);
            CHECK(bench.connection.calls == Calls{"begin"});
            const FakeConnection::Login& login = bench.connection.login;
            CHECK(login.address == (id == Id::MqttIp ? "mqtt://other:1883" : "mqtt://192.0.2.7:1883"));
            CHECK(login.user == (id == Id::MqttUser ? "other" : "user"));
            CHECK(login.password == (id == Id::MqttPass ? "other" : "secret"));
            CHECK(bench.client.status().error.empty());
            bench.pass_for(5000);
            CHECK(bench.connection.calls == Calls{"begin"});
        }
    }
}

TEST_CASE("before the connection is ended, everything is told to be offline: the broker forgets the last will") {
    const auto offline = [](Bench& bench) {
        const FakeConnection::Sent last = bench.connection.sent.back();
        return last.topic == bench.connection.login.will_topic && last.payload == bench.connection.login.will &&
               last.retained;
    };
    for (const Id id : {Id::MqttIp, Id::MqttUser, Id::MqttPass}) {
        for (const std::string& value : {std::string("other"), std::string()}) {
            Bench bench;
            bench.connect();
            bench.pass_for(1000);
            CHECK_FALSE(offline(bench));
            bench.set(id, value);
            bench.house.values.set<Id::MqttIdTopics>(false);  // at the same time: the old broker knows the old topic
            bench.pass();
            CHECK(bench.connection.take_calls() == Calls{"end"});
            CHECK(offline(bench));
        }
    }
    Bench bench;
    bring_to(bench, Step::Trying);
    bench.set(Id::MqttIp, "other");
    bench.pass();
    CHECK(bench.connection.sent.empty());
}

TEST_CASE("changed topics: the old one is emptied and not told to be offline") {
    Bench bench;
    bench.connect();
    bench.pass_for(1000);
    bench.house.values.set<Id::MqttIdTopics>(false);
    bench.pass();
    CHECK(bench.connection.take_calls() == Calls{"end"});
    CHECK(bench.connection.sent.back().topic == bench.connection.login.will_topic);
    CHECK(bench.connection.sent.back().payload.empty());
}

TEST_CASE("without an answer to a subscription the connection is made anew, after the usual pause") {
    Bench bench;
    bench.connection.heard = Hearing::Waiting;
    bench.connect();
    static_cast<void>(ot3::test::take_notes());
    CHECK(bench.pass_until_call() == 35'000);
    CHECK(bench.connection.take_calls() == Calls{"end"});
    CHECK(ot3::test::take_notes() == Calls{"no subscription, connecting again"});
    CHECK(bench.connection.sent.back().payload == bench.connection.login.will);
    CHECK(bench.pass_until_call() == 10'000);
    CHECK(bench.connection.take_calls() == Calls{"begin"});
    bench.connection.go_up();
    bench.pass_for(30'000);
    CHECK(bench.connection.calls.empty());  // the time counts from the new connection
    bench.connection.heard = Hearing::Yes;
    bench.pass_for(120'000);
    CHECK(bench.connection.calls.empty());
}

TEST_CASE("an answer counts also if the pass that sees it comes late, after a slow write") {
    Bench bench;
    bench.connection.heard = Hearing::Waiting;
    bench.connect();
    bench.connection.heard = Hearing::Yes;
    bench.now_ms += 60'000;
    bench.pass_for(1000);
    CHECK(bench.connection.calls.empty());
}

TEST_CASE("a subscription that could not be asked for ends the connection at once") {
    Bench bench;
    bench.connection.heard = Hearing::Failed;
    bench.pass_until_call();
    bench.connection.go_up();
    bench.connection.calls.clear();
    bench.pass();
    CHECK(bench.connection.take_calls() == Calls{"end"});
    CHECK(bench.pass_until_call() == 10'000);
}

TEST_CASE("a broker that does not allow to subscribe keeps the connection, with one line in the log") {
    Bench bench;
    bench.connect();
    bench.connection.go_down();
    bench.pass_until_call();
    static_cast<void>(ot3::test::take_notes());
    bench.connection.heard = Hearing::Refused;
    bench.connection.go_up();
    bench.connection.calls.clear();
    bench.connection.sent.clear();
    bench.pass_for(3'600'000);
    CHECK(bench.connection.calls.empty());
    CHECK(ot3::test::take_notes() == Calls{"the broker does not allow to subscribe; no command can arrive"});
    CHECK(bench.count("properties") >= 120);  // the values still go out
}

TEST_CASE("a library that says nothing at all is given up after 5 minutes") {
    Bench bench;
    for (const bool is_first : {true, false}) {
        bench.pass_until_call();
        CHECK(bench.connection.take_calls() == (is_first ? Calls{"begin"} : Calls{"again"}));
        static_cast<void>(ot3::test::take_notes());
        CHECK(bench.pass_until_call() == 300'000);
        CHECK(bench.connection.take_calls() == Calls{"end"});
        CHECK(ot3::test::take_notes() == Calls{"the library does not answer, connecting again"});
        CHECK(bench.pass_until_call() == 10'000);
        CHECK(bench.connection.take_calls() == Calls{"begin"});
        bench.connection.go_up();
        bench.pass();
        bench.connection.go_down();
    }
}

TEST_CASE("so do a changed port and TLS") {
    Bench bench;
    bench.connect();
    bench.house.values.set<Id::MqttPort>(8883);
    bench.pass_for(750);
    CHECK(bench.connection.take_calls() == Calls{"end", "begin"});
    CHECK(bench.connection.login.address == "mqtt://192.0.2.7:8883");
    bench.house.values.set<Id::MqttUseTls>(true);
    bench.pass();
    CHECK(bench.connection.take_calls() == Calls{"end"});
    CHECK(bench.pass_until_call() == 4000);
    CHECK(bench.connection.login.address == "mqtts://192.0.2.7:8883");
}

TEST_CASE("without an address the connection ends; with a new one it comes back") {
    Bench bench;
    bench.connect();
    bench.set(Id::MqttIp, "");
    bench.pass_for(60'000);
    CHECK(bench.connection.take_calls() == Calls{"end"});
    CHECK_FALSE(bench.client.status().in_use);
    CHECK_FALSE(bench.client.status().connected);
    bench.set(Id::MqttIp, "192.0.2.8");
    CHECK(bench.pass_until_call() == 750);
    CHECK(bench.connection.calls == Calls{"begin"});
}

TEST_CASE("another setting does not touch the connection, but the next one is made with it") {
    Bench bench;
    bench.connect();
    bench.house.values.set<Id::MqttTimeout>(20'000);
    bench.pass_for(5000);
    CHECK(bench.connection.calls.empty());
    bench.connection.go_down();
    bench.pass_until_call();
    CHECK(bench.connection.take_calls() == Calls{"end", "begin"});
    CHECK(bench.connection.login.timeout_ms == 20'000);
    bench.connection.go_down();
    bench.pass_until_call();
    CHECK(bench.connection.calls == Calls{"again"});
}

TEST_CASE("changed topics: announced at once, then the connection is made anew after 10 s") {
    Bench bench;
    bench.connect();
    bench.pass_for(1000);
    bench.connection.sent.clear();
    bench.house.values.set<Id::MqttIdTopics>(false);
    bench.pass();
    CHECK(bench.count("homeassistant/") == 71 - 4 + 1);  // the original's without its weather service, and "Boost"
    CHECK(bench.connection.take_calls() == Calls{"end"});
    bench.house.integral = "12.3456;1700000000";
    CHECK(bench.pass_until_call() == 10'000);
    CHECK_FALSE(bench.house.integral.empty());  // stays due until there is somebody to send it to
    CHECK(bench.connection.calls == Calls{"begin"});
    CHECK(bench.connection.login.will_topic == "diyless_thermostat/avail");
    bench.connection.go_up();
    bench.connection.filters.clear();
    bench.pass();
    CHECK(bench.connection.filters.front() == "diyless_thermostat/cmnd/#");
}

TEST_CASE("a library that cannot start is asked again after 10 s") {
    Bench bench;
    bench.connection.can_begin = false;
    bench.pass_until_call();
    bench.connection.calls.clear();
    CHECK(bench.pass_until_call() == 10'000);
    CHECK(bench.connection.calls == Calls{"begin"});
}

TEST_CASE("TLS on the usual port without TLS gives one line in the log, not one per attempt") {
    struct Row {
        bool tls;
        std::int32_t port;
        std::size_t lines;
    };
    for (const Row& row : {Row{true, 1883, 1}, Row{true, 8883, 0}, Row{false, 1883, 0}}) {
        INFO(row.tls, " ", row.port);
        Bench bench;
        bench.house.values.set<Id::MqttUseTls>(row.tls);
        bench.house.values.set<Id::MqttPort>(row.port);
        static_cast<void>(ot3::test::take_notes());
        for (int attempt = 0; attempt < 3; ++attempt) {
            bench.pass_until_call();
            bench.connection.go_down();
        }
        CHECK(ot3::test::take_notes().size() == row.lines);
    }
}

TEST_CASE("a login that the library would cut or that does not fit is not used") {
    for (const std::string& password : {std::string("a\0b", 3), std::string(5000, 'x')}) {
        Bench bench;
        bench.set(Id::MqttPass, password);
        static_cast<void>(ot3::test::take_notes());
        bench.pass_for(10'000);
        CHECK(bench.connection.calls.empty());
        CHECK(ot3::test::take_notes() == Calls{"address, user or password cannot be used"});
        CHECK(bench.client.status().error == "MQTT error");
        bench.set(Id::MqttIp, "");
        bench.pass();
        CHECK(bench.client.status().error.empty());
        bench.set(Id::MqttIp, "192.0.2.7");
        bench.set(Id::MqttPass, "good");
        bench.pass_for(750);
        CHECK(bench.connection.calls == Calls{"begin"});
        CHECK(bench.client.status().error.empty());
    }
}

}  // namespace
