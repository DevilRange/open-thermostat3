#include "wifi_radio.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "radio_double.h"
#include "wifi.h"
#include "wifi_library_double.h"

/// WifiRadio against a simulated ESP-IDF library: above all, whether a network is really in the storage.
namespace {

using ot3::network::Names;
using ot3::network::RadioEvent;
using ot3::network::Storage;
using ot3::network::Wifi;
using ot3::network::WifiCredentials;
using ot3::network::WifiRadio;
using ot3::test::credentials;
using ot3::test::wifi_library;
using ot3::test::WifiLibrary;
using Attempt = ot3::network::Radio::Attempt;

struct RadioBench {
    WifiLibrary& library = wifi_library() = {};  // first: the radio registers with it
    WifiRadio radio{Storage::Works, ot3::network::names_of({0xA0, 0xB1, 0xC2, 0x0D, 0xEE, 0x7F})};
};

/// What the unit finds when it has started again.
WifiCredentials after_restart(WifiRadio& radio) {
    wifi_library().restart();
    const std::optional<WifiCredentials> network = radio.stored();
    REQUIRE(network.has_value());
    return *network;
}

TEST_CASE("a network that has given an address is still there after a restart") {
    RadioBench bench;
    const WifiCredentials home = credentials("Home", "right-one");
    REQUIRE(bench.radio.start(true));
    CHECK(bench.radio.connect(home) == Attempt::Begun);
    CHECK(bench.library.writes == 0);  // a wrong password must not replace a good one
    CHECK(bench.radio.store(home));
    const WifiCredentials found = after_restart(bench.radio);
    CHECK(found.name.view() == "Home");
    CHECK(found.password.view() == "right-one");
}

TEST_CASE("the longest name and password are stored whole") {
    RadioBench bench;
    const std::string name(32, 'n');
    const std::string password(63, 'p');
    const WifiCredentials longest = credentials(name, password);
    REQUIRE(bench.radio.start(true));
    CHECK(bench.radio.connect(longest) == Attempt::Begun);
    CHECK(bench.radio.store(longest));
    const WifiCredentials found = after_restart(bench.radio);
    CHECK(found.name.view() == name);
    CHECK(found.password.view() == password);
}

TEST_CASE("storing that did not work is never called stored, and the next try writes again") {
    RadioBench bench;
    const WifiCredentials home = credentials("Home", "right-one");
    REQUIRE(bench.radio.start(true));
    CHECK(bench.radio.connect(home) == Attempt::Begun);
    bench.library.loses_writes = true;
    CHECK_FALSE(bench.radio.store(home));
    CHECK_FALSE(bench.radio.store(home));
    bench.library.loses_writes = false;
    CHECK(bench.radio.store(home));
    CHECK(bench.library.writes == 3);
    CHECK(bench.library.storage == WIFI_STORAGE_RAM);  // the next network is only tried

    CHECK(bench.radio.store(credentials("Home", "new-one")));
    CHECK(after_restart(bench.radio).password.view() == "new-one");
}

TEST_CASE("what is stored is what was tried: nothing changes for the original or on the air") {
    RadioBench bench;
    const WifiCredentials home = credentials("Home", "right-one");
    REQUIRE(bench.radio.start(true));
    CHECK(bench.radio.connect(home) == Attempt::Begun);
    CHECK(bench.radio.store(home));
    CHECK(bench.library.flash.listen_interval == 3);
    CHECK(bench.library.memory.listen_interval == 3);
}

TEST_CASE("a network is forgotten for good, with the driver and in a start without it") {
    for (const bool has_driver : {true, false}) {
        CAPTURE(has_driver);
        RadioBench bench;
        REQUIRE(bench.radio.start(true));
        CHECK(bench.radio.connect(credentials("Home", "right-one")) == Attempt::Begun);
        CHECK(bench.radio.store(credentials("Home", "right-one")));
        bench.library.calls.clear();
        if (has_driver) {
            bench.radio.forget();
        } else {
            WifiRadio::forget_without_driver();
            CHECK(bench.library.calls == std::vector<std::string>{"erase the stored network", "commit"});
        }
        const WifiCredentials found = after_restart(bench.radio);
        CHECK(found.name.view().empty());
        CHECK(found.password.view().empty());
    }
}

TEST_CASE("decision 63: which kinds of network need a password that everybody there shares") {
    constexpr std::array kWithPassword = {
        WIFI_AUTH_WEP,      WIFI_AUTH_WPA_PSK,       WIFI_AUTH_WPA2_PSK,     WIFI_AUTH_WPA_WPA2_PSK,
        WIFI_AUTH_WPA3_PSK, WIFI_AUTH_WPA2_WPA3_PSK, WIFI_AUTH_WPA3_EXT_PSK, WIFI_AUTH_WPA3_EXT_PSK_MIXED_MODE};
    RadioBench bench;
    REQUIRE(bench.radio.start(true));
    for (int number = WIFI_AUTH_OPEN; number <= WIFI_AUTH_MAX; ++number) {  // the last one is no kind that is known
        CAPTURE(number);
        bench.library.kind_around = static_cast<wifi_auth_mode_t>(number);
        std::array<ot3::network::SeenNetwork, 3> found;
        REQUIRE(bench.radio.take_found(found) == 1);
        const bool expected = std::ranges::find(kWithPassword, bench.library.kind_around) != kWithPassword.end();
        CHECK(found[0].needs_password == expected);
        CHECK(found[0].security == number);
    }
}

/// The whole way from the screen: Wifi on WifiRadio on the simulated library.
struct ScreenBench : RadioBench {
    ScreenBench() {
        library.flash = library.memory = field("Home", "secret-1");
        begin();
    }
    static wifi_sta_config_t field(const std::string& name, const std::string& password) {
        wifi_sta_config_t data{.listen_interval = 3};
        std::ranges::copy(name, std::begin(data.ssid));
        std::ranges::copy(password, std::begin(data.password));
        return data;
    }
    void begin() {
        wifi.emplace(radio);
        wifi->start(now_ms);
        tell(WIFI_EVENT_STA_START);
        join();
    }
    void tell(std::int32_t event, void* data = nullptr) {
        library.on_wifi(library.listener, WIFI_EVENT, event, data);
        wifi->pass(now_ms);
    }
    void join() {
        library.has_link = true;
        library.address = 0x0700A8C0;
        tell(WIFI_EVENT_STA_CONNECTED);
        ip_event_got_ip_t got{};
        got.ip_info.ip.addr = library.address;
        library.on_address(library.listener, IP_EVENT, IP_EVENT_STA_GOT_IP, &got);
        wifi->pass(now_ms);
    }
    /// Another network from the screen. The driver tells that it has left the one before.
    void choose(const char* name) {
        wifi->replace_network(credentials(name, "secret-2"), now_ms);
        wifi_event_sta_disconnected_t left{};
        left.reason = 8;
        tell(WIFI_EVENT_STA_DISCONNECTED, &left);
    }
    void wait(std::uint32_t duration_ms) {
        for (std::uint32_t waited = 0; waited < duration_ms; ++waited) {
            wifi->pass(++now_ms);
        }
    }
    /// As the application does it: not before the storing has ended.
    void restart() {
        CHECK(wifi->keeping() != Wifi::Keeping::Storing);
        const auto on_wifi = library.on_wifi;
        const auto on_address = library.on_address;
        void* const listener = library.listener;
        library.restart();
        library.on_wifi = on_wifi;
        library.on_address = on_address;
        library.listener = listener;
        begin();
    }
    std::uint32_t now_ms = 5000;
    std::optional<Wifi> wifi;
};

TEST_CASE("a network from the screen: the driver refuses for 300 ms, a pass every millisecond; stored exactly once") {
    ScreenBench bench;
    bench.library.is_connecting = true;
    bench.choose("Other");
    bench.wait(300);
    CHECK(bench.wifi->keeping() == Wifi::Keeping::Storing);
    bench.library.is_connecting = false;
    bench.wait(1000);
    CHECK(bench.wifi->keeping() == Wifi::Keeping::Stored);
    CHECK(bench.library.writes == 1);
    bench.restart();
    CHECK(bench.wifi->network()->name.view() == "Other");
}

TEST_CASE("after every restart the unit has the network that was last reported as stored") {
    ScreenBench bench;
    std::string expected = "Home";
    for (const char* name : {"A", "A", "B", "A", "lost", "B", "B"}) {
        CAPTURE(name);
        bench.library.loses_writes = std::string_view(name) == "lost";
        bench.choose(name);
        bench.wait(1500);
        if (bench.library.loses_writes) {
            CHECK(bench.wifi->keeping() == Wifi::Keeping::Failed);
        } else {
            CHECK(bench.wifi->keeping() == Wifi::Keeping::Stored);
            expected = name;
        }
        bench.restart();
        REQUIRE(bench.wifi->network().has_value());
        CHECK(bench.wifi->network()->name.view() == expected);
    }
}

TEST_CASE("a driver that is busy stores nothing and says so") {
    RadioBench bench;
    REQUIRE(bench.radio.start(true));
    bench.library.is_connecting = true;
    CHECK_FALSE(bench.radio.store(credentials("Home", "right-one")));
    CHECK(bench.library.writes == 0);
    CHECK(bench.library.storage == WIFI_STORAGE_RAM);
}

TEST_CASE("link and address are asked of the driver") {
    RadioBench bench;
    CHECK_FALSE(bench.radio.is_connected());
    bench.library.has_link = true;
    CHECK_FALSE(bench.radio.is_connected());  // joined without an address
    bench.library.address = 0x0700A8C0;
    CHECK(bench.radio.is_connected());
    bench.library.has_link = false;
    CHECK_FALSE(bench.radio.is_connected());
}

TEST_CASE("the driver never prints the unit's number, and says as much as before afterwards") {
    for (const esp_log_level_t level : {ESP_LOG_INFO, ESP_LOG_WARN}) {
        RadioBench bench;
        bench.library.log_level = level;
        REQUIRE(bench.radio.start(true));
        CHECK(bench.library.log_level == level);
        bench.radio.close_setup_network();
        CHECK(bench.library.log_level == level);
        CHECK(bench.library.told_numbers == 0);
    }
}

TEST_CASE("only a password that is the wanted one counts as stored") {
    RadioBench bench;
    REQUIRE(bench.radio.start(true));
    CHECK(bench.radio.store(credentials("Home", "old-one")));
    bench.library.loses_writes = true;
    CHECK_FALSE(bench.radio.store(credentials("Home", "new-one")));
    CHECK_FALSE(bench.radio.store(credentials("Home", "")));
}

}  // namespace
