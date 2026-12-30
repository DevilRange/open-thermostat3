// The two sensors of burner protection (F05) at the broker, with the mark in the flash that they are there. The whole
// unit with its real client; every case ends with what stands in the flash.
#include <doctest/doctest.h>

#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>

#include "cases/broker_rig.h"
#include "ot3/our_entries.h"

namespace {

using ot3::device_test::BrokerRig;
using ot3::device_test::TakingBroker;
using ot3::settings::Id;
using ot3::sim::Board;
using Flash = Board::Namespace;

constexpr const char* kOurs = "nvs1/ot3";
constexpr std::string_view kState = "/stat/things/thermostat/properties";
constexpr std::uint32_t kRemovalMs = 60'000;
constexpr std::uint32_t kPassesMs = 1'000;

bool is_marked(const Flash& ours) {
    return ours.contains(std::string(ot3::our_entries::kBurnerAnnounced));
}

bool is_sensor(const TakingBroker::Taken& message) {
    return message.topic.ends_with("/burnerProt/config") || message.topic.ends_with("/burnerProtEnd/config");
}

/// Messages about the two sensors since the last call: `+` announced, `-` removed.
std::string take_sensors(BrokerRig& rig) {
    std::string seen;
    for (const TakingBroker::Taken& message : rig.broker.taken) {
        if (is_sensor(message)) {
            CHECK(message.retained);
            seen += message.payload.empty() ? '-' : '+';
        }
    }
    rig.broker.taken.clear();
    return seen;
}

/// Runs a unit with this flash, and leaves in it what is there at the end.
void run_with(Flash& ours, std::uint32_t longest_ms, const std::function<void(BrokerRig&, Board&)>& body) {
    Board* used = nullptr;
    const auto prepare = [&](Board& board) {
        used = &board;
        board.flash_namespace(kOurs) = ours;
    };
    BrokerRig::run_prepared(prepare, longest_ms, [&](BrokerRig& rig) {
        body(rig, *used);
        ours = used->flash_namespace(kOurs);
    });
}

void switch_protection(BrokerRig& rig, std::uint8_t level) {
    rig.unit.values.set<Id::BurnerProt>(level);
}

}  // namespace

TEST_CASE("F05: the mark is in the flash when the first announcement goes out, so that no power cut leaves a sensor") {
    Flash at_the_cut;
    Flash ours;
    run_with(ours, 60'000, [&](BrokerRig& rig, Board& board) {
        rig.work_for(10'000);
        CHECK(take_sensors(rig).empty());
        CHECK_FALSE(is_marked(board.flash_namespace(kOurs)));
        bool is_first = true;
        rig.broker.on_message = [&](const TakingBroker::Taken& message) {
            if (is_sensor(message) && is_first) {
                is_first = false;
                at_the_cut = board.flash_namespace(kOurs);
            }
        };
        switch_protection(rig, 2);
        rig.work_for(kPassesMs);
        CHECK(take_sensors(rig) == "++");
    });
    REQUIRE(is_marked(at_the_cut));
    REQUIRE_FALSE(at_the_cut.contains("burnerProt"));  // it was not saved yet, so the protection is off now

    run_with(at_the_cut, 200'000, [](BrokerRig& rig, Board& board) {
        rig.work_for(5'000);
        CHECK(take_sensors(rig) == "--");
        rig.work_for(kRemovalMs - 7'000);
        CHECK(is_marked(board.flash_namespace(kOurs)));
        rig.work_for(10'000);
        CHECK_FALSE(is_marked(board.flash_namespace(kOurs)));
        CHECK(take_sensors(rig).empty());
    });
    run_with(at_the_cut, 60'000, [](BrokerRig& rig, Board& /*board*/) {
        rig.work_for(20'000);
        CHECK(take_sensors(rig).empty());
    });
    CHECK_FALSE(is_marked(at_the_cut));
}

TEST_CASE("F05: without a broker nothing is marked") {
    Flash ours;
    run_with(ours, 100'000, [](BrokerRig& rig, Board& board) {
        rig.has_network = false;
        switch_protection(rig, 1);
        rig.work_for(20'000);
        CHECK_FALSE(is_marked(board.flash_namespace(kOurs)));
        rig.has_network = true;
        rig.work_for(20'000);
        CHECK(is_marked(board.flash_namespace(kOurs)));
        CHECK(take_sensors(rig) == "++");
    });
}

TEST_CASE("F05: while an update needs the flash the sensors wait, the state message does not") {
    Flash ours;
    run_with(ours, 100'000, [](BrokerRig& rig, Board& board) {
        rig.is_updating = true;
        switch_protection(rig, 3);
        rig.work_for(20'000);
        CHECK(rig.broker.last(kState).find("\"burnerProtectionNow\":{\"phase\":") != std::string::npos);
        CHECK(take_sensors(rig).empty());
        CHECK_FALSE(is_marked(board.flash_namespace(kOurs)));
        rig.is_updating = false;
        rig.work_for(kPassesMs);
        CHECK(take_sensors(rig) == "++");
    });
}

TEST_CASE("F05: what cannot be marked is not announced, is still told in the state message, and is tried again") {
    Flash ours;
    run_with(ours, 1'300'000, [](BrokerRig& rig, Board& board) {
        rig.work_for(5'000);
        board.break_flash(ot3::sim::FlashFault::OwnArea);
        switch_protection(rig, 2);
        rig.work_for(300'000);
        CHECK(rig.broker.last(kState).find("\"burnerProtectionNow\":{\"phase\":") != std::string::npos);
        CHECK(take_sensors(rig).empty());
        board.break_flash(ot3::sim::FlashFault::None);
        rig.work_for(290'000);
        CHECK(take_sensors(rig).empty());  // not in every pass: each try that fails is a line in the log
        rig.work_for(20'000);
        CHECK(take_sensors(rig) == "++");
        CHECK(is_marked(board.flash_namespace(kOurs)));
    });
}

TEST_CASE("F05: switched on again within the 60 s after the removal, the mark stays and the sensors come back") {
    Flash ours;
    run_with(ours, 400'000, [](BrokerRig& rig, Board& board) {
        switch_protection(rig, 2);
        rig.work_for(10'000);
        CHECK(take_sensors(rig) == "++");
        switch_protection(rig, 0);
        rig.work_for(kRemovalMs - 5'000);
        CHECK(take_sensors(rig) == "--");
        switch_protection(rig, 2);
        rig.work_for(200'000);
        CHECK(take_sensors(rig) == "++");
        CHECK(is_marked(board.flash_namespace(kOurs)));
    });
    CHECK(is_marked(ours));
}

TEST_CASE("F05: switched on just before the client tells that the sensors are gone, the mark stays") {
    Flash ours;
    run_with(ours, 60'000, [](BrokerRig& rig, Board& board) {
        switch_protection(rig, 2);
        rig.work_for(10'000);
        CHECK(take_sensors(rig) == "++");
        CHECK(rig.unit.unit().in_main_loop([](ot3::network::MainLoop& main) { main.burner_sensors_are_gone(); }));
        rig.work_for(10'000);
        CHECK(take_sensors(rig).empty());
        CHECK(is_marked(board.flash_namespace(kOurs)));
    });
}

TEST_CASE("F05: the connection breaks within the 60 s: removed again after the next login, and marked until then") {
    Flash ours;
    run_with(ours, 400'000, [](BrokerRig& rig, Board& board) {
        switch_protection(rig, 2);
        rig.work_for(10'000);
        CHECK(take_sensors(rig) == "++");
        switch_protection(rig, 0);
        rig.work_for(kRemovalMs - 5'000);
        CHECK(take_sensors(rig) == "--");
        rig.broker.break_off();
        rig.work_for(30'000);  // connected again after 10 s
        CHECK(take_sensors(rig) == "--");
        CHECK(is_marked(board.flash_namespace(kOurs)));
        rig.work_for(kRemovalMs);
        CHECK_FALSE(is_marked(board.flash_namespace(kOurs)));
    });
}
