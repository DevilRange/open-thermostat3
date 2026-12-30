// No password in what the parts write that talk to the libraries of Wi-Fi and MQTT, however these answer. The rest
// of the unit: tests/device/cases/secrets_test.cpp, and the set-up page: portal_test.cpp.
#include <doctest/doctest.h>

#include <string>

#include "mqtt_client_bench.h"
#include "printed_text.h"
#include "radio_double.h"
#include "wifi_library_double.h"
#include "wifi_radio.h"

namespace {

using namespace ot3::test;
using ot3::network::WifiRadio;

TEST_CASE("the Wi-Fi driver's part writes no password, also when nothing can be stored") {
    PrintedText log;
    {
        WifiLibrary& library = wifi_library() = {};
        WifiRadio radio{ot3::network::Storage::Works, ot3::network::names_of({0xA0, 0xB1, 0xC2, 0x0D, 0xEE, 0x7F})};
        CHECK(radio.start(true));
        static_cast<void>(radio.connect(credentials("Home", "Xq7first")));
        CHECK(radio.store(credentials("Home", "Xq7first")));
        library.is_connecting = true;
        static_cast<void>(radio.connect(credentials("Home", "Xq7second")));
        library.is_connecting = false;
        library.loses_writes = true;
        CHECK_FALSE(radio.store(credentials("Home", "Xq7second")));
        static_cast<void>(radio.stored());
        radio.forget();
    }
    const std::string text = log.end();
    CAPTURE(text);
    CHECK(text.find("the network was not stored") != std::string::npos);  // the log is really there
    CHECK(text.find("Xq7") == std::string::npos);
}

TEST_CASE("the client of the broker notes no password, whatever is wrong with the login") {
    std::string all;
    for (const std::string& password : {std::string("Xq7word"), std::string("Xq7\0b", 5)}) {
        ClientBench bench;
        static_cast<void>(take_notes());
        bench.set(ot3::settings::Id::MqttPass, password);
        bench.house.values.set<ot3::settings::Id::MqttUseTls>(true);
        bench.pass_for(400'000);  // the library never answers
        bench.connection.go_down(ot3::mqtt::ConnectionFault::Transport);
        bench.pass_for(400'000);
        for (const std::string& note : take_notes()) {
            all += note + '\n';
        }
    }
    CAPTURE(all);
    CHECK(all.find("TLS is on") != std::string::npos);  // the notes are really there
    CHECK(all.find("does not answer") != std::string::npos);
    CHECK(all.find("cannot be used") != std::string::npos);
    CHECK(all.find("Xq7") == std::string::npos);
}

}  // namespace
