#include <doctest/doctest.h>

#include <initializer_list>

#include "radio_double.h"
#include "wifi.h"

/// Whether the network that was entered last is really stored, and what the screen says about a missing connection.
namespace {

using ot3::network::Wifi;
using ot3::test::credentials;
using ot3::test::TryingBench;
using ot3::test::WifiBench;
using Keeping = Wifi::Keeping;
using Kind = WifiBench::Kind;
using Step = ot3::network::ConnectionState::Step;
using Trouble = ot3::network::WifiTrouble;

TEST_CASE("\"Connected\" is said only when it is known whether the network is stored") {
    TryingBench bench;
    bench.radio.stores = false;
    bench.connect();
    CHECK(bench.wifi.step() == Step::Connecting);
    CHECK(bench.wifi.keeping() == Keeping::Storing);
    SUBCASE("a later try works") {
        bench.wait(400);
        bench.radio.stores = true;
        bench.wait(200);
        CHECK(bench.wifi.keeping() == Keeping::Stored);
        CHECK(bench.radio.flash->name.view() == "Home");
    }
    SUBCASE("none works") {
        bench.radio.asked();
        bench.wait(800);
        CHECK(bench.wifi.keeping() == Keeping::Failed);
        CHECK(bench.radio.asked() == "store Home, store Home, store Home, store Home");
    }
    CHECK(bench.wifi.step() == Step::Connected);
    CHECK(bench.wifi.address().has_value());
}

TEST_CASE("save again: the same data are stored without leaving the network, and the portal waits for it") {
    TryingBench bench;
    bench.radio.stores = false;
    bench.connect();
    bench.wait(60'000);
    CHECK(bench.wifi.keeping() == Keeping::Failed);
    CHECK(bench.wifi.is_portal_open());
    bench.radio.asked();
    bench.radio.stores = true;
    const ot3::network::WifiCredentials same = *bench.wifi.network();
    bench.wifi.try_network(same, bench.now_ms);
    CHECK(bench.radio.asked() == "store Home");
    CHECK(bench.wifi.keeping() == Keeping::Stored);
    CHECK(bench.wifi.step() == Step::Connected);
    bench.wait(20'000);
    CHECK_FALSE(bench.wifi.is_portal_open());
}

TEST_CASE("the portal does not stay open for ever because nothing can be stored") {
    TryingBench bench;
    bench.radio.stores = false;
    bench.connect();
    bench.wait(302'000);
    CHECK_FALSE(bench.wifi.is_portal_open());
    CHECK(bench.wifi.address().has_value());
}

TEST_CASE("a network that is lost before it could be stored leaves the stored one alone") {
    TryingBench bench;
    bench.connect();
    bench.wifi.try_network(credentials("Other", "secret-2"), bench.now_ms);
    bench.lose(8);  // our own leaving
    bench.radio.stores = false;
    bench.connect();
    CHECK(bench.wifi.keeping() == Wifi::Keeping::Storing);
    bench.lose(201);
    CHECK(bench.wifi.step() == Step::Failed);

    bench.radio.stores = true;
    bench.radio.asked();
    bench.wait(1000);
    CHECK(bench.radio.asked() == "");
    CHECK(bench.radio.flash->name.view() == "Home");
    // "Other", which was entered last, will not be joined after a restart. As agreed with the screen, whose page shows
    // Storing until it hears Stored or Failed: a storing that is dropped ends as Failed (Wifi::drop_storing()).
    CHECK(bench.wifi.keeping() == Wifi::Keeping::Failed);
}

TEST_CASE("a late address of the network before does not get the next one stored without a test") {
    TryingBench bench;
    bench.tell({.kind = Kind::Linked});
    bench.wifi.try_network(credentials("Other", "wrong"), bench.now_ms);
    bench.tell({.kind = Kind::Addressed, .address = {192, 0, 2, 7}});  // of "Home", while the unit is leaving it
    bench.lose(8);
    CHECK(bench.radio.asked() == "disconnect, connect Other");
    bench.tell({.kind = Kind::Addressed, .address = {192, 0, 2, 7}});  // later still, during the attempt
    bench.wait(1000);
    CHECK(bench.wifi.step() == Step::Connecting);
    CHECK(bench.radio.flash->name.view().empty());

    bench.connect();
    CHECK(bench.wifi.step() == Step::Connected);
    CHECK(bench.radio.flash->name.view() == "Other");
}

TEST_CASE("the driver is still busy with the network before and refuses the next one: that one is not stored") {
    TryingBench bench;
    bench.radio.attempt = ot3::network::Radio::Attempt::Refused;
    bench.lose(8);  // the event of an earlier leaving, late
    bench.wifi.try_network(credentials("Other", "wrong"), bench.now_ms);
    bench.radio.asked();

    bench.radio.attempt = ot3::network::Radio::Attempt::Begun;
    bench.tell({.kind = Kind::Linked});  // to "Home"
    CHECK(bench.radio.asked() == "disconnect");
    bench.tell({.kind = Kind::Addressed, .address = {192, 0, 2, 7}});
    CHECK(bench.wifi.step() == Step::Connecting);
    CHECK(bench.radio.flash->name.view().empty());
    bench.lose(8);
    CHECK(bench.radio.asked() == "connect Other");
    bench.connect();
    CHECK(bench.radio.flash->name.view() == "Other");
}

TEST_CASE("a network from the screen that a phone replaces before it is stored does not count as stored") {
    WifiBench bench;
    bench.tell({.kind = Kind::Started});
    bench.radio.stores = false;
    bench.wifi.replace_network(credentials("Screen", "secret-1"), bench.now_ms);
    REQUIRE(bench.wifi.keeping() == Keeping::Storing);
    bench.wifi.try_network(credentials("Phone", "secret-2"), bench.now_ms);
    CHECK(bench.wifi.keeping() == Keeping::Failed);
    bench.radio.stores = true;
    bench.lose(8);
    bench.connect();
    CHECK(bench.wifi.keeping() == Keeping::Stored);
    CHECK(bench.radio.flash->name.view() == "Phone");
}

TEST_CASE("B168: the cause of two failures is gone as soon as the unit has joined the network, before any address") {
    for (const std::uint8_t reason : {std::uint8_t{201}, std::uint8_t{15}}) {
        CAPTURE(int{reason});
        WifiBench bench("Home");
        bench.tell({.kind = Kind::Started});
        bench.lose(reason);
        bench.lose(reason);
        CHECK(bench.wifi.trouble() != Trouble::None);
        bench.tell({.kind = Kind::Linked});
        CHECK(bench.wifi.trouble() == Trouble::None);
        bench.wait(59'000);
        CHECK(bench.wifi.trouble() == Trouble::None);
    }
}

TEST_CASE("the event of the own leaving comes 1.5 s late: the unit waits for it") {
    TryingBench bench;
    bench.wifi.try_network(credentials("Other", "right"), bench.now_ms);
    bench.wait(1500);
    CHECK(bench.radio.asked() == "disconnect");
    bench.lose(8);
    CHECK(bench.radio.asked() == "connect Other");
}

TEST_CASE("a network from the screen: no try to store while the unit is leaving, however fast the main loop is") {
    WifiBench bench("Home");
    bench.tell({.kind = Kind::Started});
    bench.connect();
    bench.radio.asked();
    bench.radio.stores = false;  // a driver that is not ready
    bench.wifi.replace_network(credentials("Other", "secret-1"), bench.now_ms);
    for (int pass = 0; pass < 1999; ++pass) {
        bench.wifi.pass(++bench.now_ms);
    }
    CHECK(bench.radio.asked() == "disconnect");
    CHECK(bench.wifi.keeping() == Keeping::Storing);
    bench.radio.stores = true;
    bench.wait(100);
    CHECK(bench.radio.asked() == "store Other, connect Other");
    CHECK(bench.wifi.keeping() == Keeping::Stored);
}

TEST_CASE("a network from the screen that cannot be stored is reported, used until the restart, and saved again") {
    WifiBench bench("Home");
    bench.tell({.kind = Kind::Started});
    bench.connect();
    bench.radio.stores = false;
    bench.wifi.replace_network(credentials("Other", "secret-1"), bench.now_ms);
    bench.lose(8);
    CHECK(bench.wifi.keeping() == Keeping::Storing);
    bench.radio.asked();
    bench.wait(1000);
    CHECK(bench.wifi.keeping() == Keeping::Failed);
    CHECK(bench.radio.asked() == "store Other, store Other, store Other, store Other, connect Other");
    CHECK(bench.radio.flash->name.view() == "Home");
    bench.connect();
    bench.radio.stores = true;
    bench.wifi.replace_network(credentials("Other", "secret-1"), bench.now_ms);
    bench.lose(8);
    CHECK(bench.wifi.keeping() == Keeping::Stored);
    CHECK(bench.radio.flash->name.view() == "Other");
}

TEST_CASE("decision 61: a cause is named after two attempts in a row with the same end") {
    const auto after = [](std::initializer_list<std::uint8_t> reasons) {
        WifiBench bench("Home");
        bench.tell({.kind = Kind::Started});
        for (const std::uint8_t reason : reasons) {
            bench.lose(reason);
        }
        return bench.wifi.trouble();
    };
    CHECK(after({}) == Trouble::None);
    CHECK(after({201}) == Trouble::None);
    CHECK(after({201, 201}) == Trouble::NotFound);
    CHECK(after({15, 15}) == Trouble::CheckPassword);
    CHECK(after({204, 204}) == Trouble::CheckPassword);
    CHECK(after({15, 204}) == Trouble::CheckPassword);
    CHECK(after({201, 15}) == Trouble::None);
    CHECK(after({201, 15, 15}) == Trouble::CheckPassword);
    CHECK(after({15, 15, 201}) == Trouble::None);
    for (const std::uint8_t uncertain : std::initializer_list<std::uint8_t>{202, 205, 210, 211, 8, 14, 200}) {
        CAPTURE(uncertain);
        CHECK(after({uncertain, uncertain}) == Trouble::None);
        CHECK(after({15, 15, uncertain}) == Trouble::None);
    }
}

TEST_CASE("decision 61: what takes the cause away, and what does not") {
    WifiBench bench("Home");
    bench.tell({.kind = Kind::Started});
    bench.lose(201);
    bench.lose(201);
    CHECK(bench.wifi.trouble() == Trouble::NotFound);
    SUBCASE("a search stops an attempt, which says nothing about the network") {
        CHECK(bench.wifi.start_search(bench.now_ms));
        bench.lose(8);
        bench.tell({.kind = Kind::SearchEnded, .worked = true});
        CHECK(bench.wifi.trouble() == Trouble::NotFound);
    }
    SUBCASE("an attempt that ends without an event") {
        bench.wait(30'000);
        CHECK(bench.wifi.trouble() == Trouble::None);
    }
    SUBCASE("an address; the end of a good connection is not a failed attempt") {
        bench.connect();
        CHECK(bench.wifi.trouble() == Trouble::None);
        bench.lose(15);
        CHECK(bench.wifi.trouble() == Trouble::None);
        bench.lose(15);
        CHECK(bench.wifi.trouble() == Trouble::None);
        bench.lose(15);
        CHECK(bench.wifi.trouble() == Trouble::CheckPassword);
    }
    SUBCASE("another network, or none") {
        bench.wifi.replace_network(credentials("Other", "secret-1"), bench.now_ms);
        CHECK(bench.wifi.trouble() == Trouble::None);
        bench.lose(8);
        bench.lose(201);
        bench.lose(201);
        CHECK(bench.wifi.trouble() == Trouble::NotFound);
        bench.wifi.forget_network(bench.now_ms);
        CHECK(bench.wifi.trouble() == Trouble::None);
    }
}

TEST_CASE("decision 61: while the set-up network is open, only its page names the cause") {
    TryingBench bench;
    bench.lose(201);
    bench.wifi.try_network(credentials("Home", "secret-1"), bench.now_ms);
    bench.lose(201);
    CHECK(bench.wifi.failure() == "Network not found");
    CHECK(bench.wifi.trouble() == Trouble::None);
}

TEST_CASE("a network from the screen is stored, a forgotten one is not used again") {
    WifiBench bench("Home");
    bench.tell({.kind = Kind::Started});
    bench.radio.asked();
    bench.wifi.replace_network(credentials("Other", "secret-1"), bench.now_ms);
    CHECK(bench.radio.asked() == "disconnect");
    bench.wait(2100);  // no event
    CHECK(bench.radio.asked() == "store Other, connect Other");
    bench.wifi.forget_network(bench.now_ms);
    bench.lose(8);
    bench.wait(120'000);
    CHECK(bench.radio.asked() == "forget, disconnect");
    CHECK(bench.radio.flash->name.view().empty());
}

}  // namespace
