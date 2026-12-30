#include "wifi.h"

#include <doctest/doctest.h>

#include <string>

#include "radio_double.h"

namespace {

using ot3::network::Ipv4;
using ot3::network::Radio;
using ot3::network::SeenNetwork;
using ot3::network::Wifi;
using ot3::test::credentials;
using ot3::test::TryingBench;
using ot3::test::WifiBench;
using Kind = WifiBench::Kind;
using Step = ot3::network::ConnectionState::Step;

constexpr std::uint8_t kNotFound = 201;
constexpr std::uint8_t kWrongPassword = 15;
constexpr std::uint8_t kExpired = 2;
constexpr std::uint8_t kBeaconLost = 200;

SeenNetwork seen(std::string_view name, std::int8_t signal_dbm) {
    SeenNetwork result{.signal_dbm = signal_dbm, .security = 3};
    result.name.add(name);
    return result;
}

TEST_CASE("a stored network: connects at the start and at once after every loss") {
    WifiBench bench("Home");
    CHECK(bench.radio.asked() == "start station");
    CHECK_FALSE(bench.wifi.is_portal_open());
    bench.tell({.kind = Kind::Started});
    CHECK(bench.radio.asked() == "connect Home");
    bench.connect();
    CHECK(bench.wifi.address() == Ipv4{192, 0, 2, 7});
    bench.wait(3'600'000);
    CHECK(bench.radio.asked().empty());
    for (int loss = 0; loss < 100; ++loss) {
        bench.lose(kNotFound);
        CHECK_FALSE(bench.wifi.address().has_value());
        CHECK(bench.radio.asked() == "connect Home");
    }
    bench.connect();
    CHECK(bench.wifi.address().has_value());
    CHECK_FALSE(bench.wifi.is_portal_open());  // never by itself
}

TEST_CASE("B151: the router is off for three hours and comes back with another address") {
    constexpr std::uint32_t kAttemptMs = 2500;
    WifiBench bench("Home", 0xFFC0'0000U);  // the counter of the milliseconds ends on the way
    bench.tell({.kind = Kind::Started});
    bench.connect();
    bench.lose(kBeaconLost);
    int attempts = 0;
    for (std::uint32_t off_ms = 0; off_ms < 3 * 3'600'000U; off_ms += kAttemptMs) {
        attempts += bench.radio.asked() == "connect Home" || off_ms == 0 ? 1 : 0;
        bench.wait(kAttemptMs);
        const bool is_silent = off_ms % (100 * kAttemptMs) == 0;  // now and then the driver tells nothing
        if (is_silent) {
            bench.wait(31'000);
        }
        bench.lose(kNotFound);
    }
    CHECK(attempts > 4000);
    CHECK_FALSE(bench.wifi.is_portal_open());
    bench.tell({.kind = Kind::Linked});
    bench.tell({.kind = Kind::Addressed, .address = {198, 51, 100, 20}});
    CHECK(bench.wifi.address() == Ipv4{198, 51, 100, 20});
}

TEST_CASE("B151: an attempt that the driver refuses, or without an event, is repeated after 30 s") {
    WifiBench bench("Home", 0xFFFF'F000U);  // over the end of the counter
    bench.radio.asked();
    bench.radio.attempt = Radio::Attempt::Refused;
    bench.tell({.kind = Kind::Started});
    CHECK(bench.radio.asked() == "connect Home");
    bench.wait(29'900);
    CHECK(bench.radio.asked().empty());
    bench.radio.attempt = Radio::Attempt::Begun;
    bench.wait(200);
    CHECK(bench.radio.asked() == "connect Home");
    bench.wait(29'800);
    CHECK(bench.radio.asked().empty());
    bench.wait(2300);  // the attempt is ended first, and that also gives no event
    CHECK(bench.radio.asked() == "disconnect, connect Home");
}

TEST_CASE("B151: a loss that the driver does not report is found by asking it") {
    WifiBench bench("Home");
    bench.tell({.kind = Kind::Started});
    bench.connect();
    bench.wait(3'600'000);
    CHECK(bench.radio.asked() == "start station, connect Home");  // a good connection is left alone
    CHECK(bench.wifi.address().has_value());

    bench.radio.connected = false;
    bench.wait(30'000);
    CHECK(bench.radio.asked() == "disconnect");
    bench.wait(2000);
    CHECK_FALSE(bench.wifi.address().has_value());
    CHECK(bench.radio.asked() == "connect Home");
    bench.connect();
    CHECK(bench.wifi.address().has_value());
}

TEST_CASE("B151: a driver that never says anything is asked again and again") {
    WifiBench bench("Home");
    bench.wait(30'000);  // not even that it has started
    CHECK(bench.radio.asked() == "start station, start station, connect Home");
    for (int attempt = 0; attempt < 100; ++attempt) {
        bench.wait(32'000);
        CHECK(bench.radio.asked() == "disconnect, connect Home");
    }
    bench.connect();
    CHECK(bench.wifi.address().has_value());
}

TEST_CASE("a router that gives no address gets 60 s") {
    WifiBench bench("Home");
    bench.tell({.kind = Kind::Started});
    bench.tell({.kind = Kind::Linked});
    bench.radio.asked();
    bench.wait(59'900);
    CHECK(bench.radio.asked().empty());
    bench.wait(200);
    CHECK(bench.radio.asked() == "disconnect");
    bench.lose(8);
    CHECK(bench.radio.asked() == "connect Home");
}

TEST_CASE("a driver that does not start is started again") {
    WifiBench bench("Home");
    bench.radio.asked();
    bench.radio.starts = false;
    bench.wait(90'000);
    CHECK(bench.radio.asked() == "start station, start station, start station");
}

TEST_CASE("without a network, or if it cannot be read, the portal opens") {
    WifiBench bench;
    bench.tell({.kind = Kind::Started});
    CHECK(bench.radio.asked() == "start portal");
    CHECK(bench.wifi.is_portal_open());
    bench.wait(3'600'000);
    CHECK(bench.radio.asked().empty());

    ot3::test::TestRadio radio;
    radio.flash.reset();
    Wifi wifi(radio);
    wifi.start(0);
    CHECK(wifi.is_portal_open());
    CHECK_FALSE(wifi.network().has_value());
}

TEST_CASE("a late event of our own leaving is no reason why the next network fails") {
    constexpr std::uint8_t kOwnLeaving = 8;
    TryingBench bench;
    bench.connect();
    bench.wifi.try_network(credentials("Other", "secret-2"), bench.now_ms);
    bench.wait(400);
    bench.lose(kOwnLeaving);
    CHECK(bench.wifi.step() == Step::Connecting);
    bench.wait(60'000);
    CHECK(bench.wifi.step() == Step::Failed);
    CHECK(bench.wifi.failure().empty());  // the page says "Could not connect"
}

TEST_CASE("B149: wrong name, wrong password, right one; only the last one is stored") {
    TryingBench bench;
    CHECK(bench.wifi.step() == Step::Connecting);
    bench.lose(kNotFound);
    CHECK(bench.wifi.step() == Step::Failed);
    CHECK(bench.wifi.failure() == "Network not found");
    bench.wait(120'000);
    CHECK(bench.radio.asked().empty());  // the refused data are gone

    bench.wifi.try_network(credentials("Home", "secret-2"), bench.now_ms);
    bench.lose(kWrongPassword);
    CHECK(bench.wifi.failure() == "Incorrect password");
    CHECK(bench.radio.asked() == "connect Home");
    CHECK(bench.radio.flash->name.view().empty());  // a restart now opens the portal again

    bench.wifi.try_network(credentials("Home", "secret-3"), bench.now_ms);
    bench.connect();
    CHECK(bench.wifi.step() == Step::Connected);
    CHECK(bench.radio.asked() == "connect Home, store Home");
    CHECK(bench.radio.flash->password.view() == "secret-3");
}

TEST_CASE("a passing fault does not end a try, but it ends after 55 s") {
    TryingBench bench;
    bench.lose(kExpired);
    CHECK(bench.radio.asked() == "connect Home");
    CHECK(bench.wifi.step() == Step::Connecting);
    bench.wait(54'900);
    CHECK(bench.wifi.step() == Step::Connecting);
    bench.wait(200);
    CHECK(bench.wifi.step() == Step::Failed);
    CHECK(bench.wifi.failure() == "Incorrect password");

    TryingBench slow;  // linked, but no address: the reason is not known
    slow.tell({.kind = Kind::Linked});
    slow.wait(55'100);
    CHECK(slow.wifi.step() == Step::Failed);
    CHECK(slow.wifi.failure().empty());
}

TEST_CASE("data that no network can have fail at once") {
    WifiBench bench;
    bench.tell({.kind = Kind::Started});
    bench.radio.attempt = Radio::Attempt::Unusable;
    bench.wifi.try_network(credentials("Home", "x"), bench.now_ms);
    CHECK(bench.wifi.step() == Step::Failed);
    CHECK(bench.wifi.failure() == "Incorrect password");
}

TEST_CASE("another network while one is being tried") {
    TryingBench bench;
    bench.wifi.try_network(credentials("Other", "secret-1"), bench.now_ms);
    CHECK(bench.radio.asked() == "disconnect");
    bench.lose(kWrongPassword);  // still from the first one
    CHECK(bench.wifi.step() == Step::Connecting);
    CHECK(bench.radio.asked() == "connect Other");
}

TEST_CASE("the portal closes 20 s after the connection, or when the page is done; no restart") {
    TryingBench bench;
    bench.wifi.end_portal(bench.now_ms);  // too early, nothing to be done with
    bench.connect();
    bench.radio.asked();
    bench.wait(19'900);
    CHECK(bench.wifi.is_portal_open());
    bench.wait(200);
    CHECK_FALSE(bench.wifi.is_portal_open());
    CHECK(bench.radio.asked() == "close portal");
    CHECK(bench.wifi.address().has_value());
    bench.lose(kExpired);
    CHECK(bench.radio.asked() == "connect Home");

    TryingBench quick;
    quick.connect();
    quick.wifi.end_portal(quick.now_ms);
    quick.wait(900);
    CHECK(quick.wifi.is_portal_open());  // the answer to the page is still on its way
    quick.wait(200);
    CHECK_FALSE(quick.wifi.is_portal_open());
}

TEST_CASE("B144: without a storage the network that was typed works until the restart") {
    TryingBench bench;
    bench.radio.stores = false;
    bench.connect();
    bench.radio.asked();
    bench.wait(60'000);
    CHECK(bench.wifi.address().has_value());
    CHECK(bench.wifi.is_portal_open());  // time to save again
    bench.wifi.end_portal(bench.now_ms);
    bench.wait(1000);
    CHECK_FALSE(bench.wifi.is_portal_open());
    bench.radio.asked();
    bench.lose(kExpired);
    CHECK(bench.radio.asked() == "connect Home");  // no more tries to store
}

TEST_CASE("search: beside a connection, and in place of an attempt that is repeated afterwards") {
    WifiBench bench("Home");
    CHECK_FALSE(bench.wifi.start_search(bench.now_ms));  // the driver has not started
    bench.tell({.kind = Kind::Started});
    bench.radio.asked();
    bench.radio.around = {seen("Home", -40), seen("", -50), seen("Other", -60)};
    CHECK(bench.wifi.start_search(bench.now_ms));
    CHECK(bench.wifi.start_search(bench.now_ms));
    CHECK(bench.radio.asked() == "disconnect");
    CHECK(bench.wifi.search() == Wifi::Search::Running);
    bench.lose(8);
    CHECK(bench.radio.asked() == "search");
    bench.tell({.kind = Kind::SearchEnded, .worked = true});
    CHECK(bench.radio.asked() == "connect Home");
    REQUIRE(bench.wifi.found().size() == 2);  // without the hidden one
    CHECK(bench.wifi.found()[1].name.view() == "Other");

    bench.connect();
    CHECK(bench.wifi.start_search(bench.now_ms));
    CHECK(bench.radio.asked() == "search");
    CHECK(bench.wifi.address().has_value());
    bench.wait(8100);  // no result
    CHECK(bench.wifi.search() == Wifi::Search::None);
    CHECK(bench.wifi.found().size() == 2);
}

TEST_CASE("search in the portal: not while a network is tried") {
    WifiBench bench;
    bench.tell({.kind = Kind::Started});
    CHECK(bench.wifi.start_search(bench.now_ms));
    bench.wifi.try_network(credentials("Home", "secret-1"), bench.now_ms);
    CHECK(bench.radio.asked() == "start portal, search");  // the attempt waits for the search
    bench.tell({.kind = Kind::SearchEnded, .worked = true});
    CHECK(bench.radio.asked() == "connect Home");
    CHECK_FALSE(bench.wifi.start_search(bench.now_ms));
}

}  // namespace
