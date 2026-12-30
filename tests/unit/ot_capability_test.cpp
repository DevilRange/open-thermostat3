// Capability map and the health check that puts values in quarantine.
#include "ot3/ot_capability.h"

#include <doctest/doctest.h>

#include <array>

#include "ot3/ot_data_id.h"
#include "ot3/ot_health.h"

namespace ot3::link {
namespace {

constexpr std::uint32_t kHourMs = 3'600'000;
constexpr std::uint8_t kReturn = data_id::kReturnTemperature;
constexpr std::uint8_t kOutside = data_id::kOutsideTemperature;
constexpr std::uint8_t kStarts = data_id::kBurnerStarts;

void answer(CapabilityMap& map, std::uint8_t data_id, MessageType type) {
    map.learn({.type = type, .data_id = data_id});
}

TEST_CASE("an ID is dropped after three times unknown") {
    CapabilityMap map(true);
    CHECK(map.state(kReturn) == Capability::Probing);
    answer(map, kReturn, MessageType::UnknownDataId);
    answer(map, kReturn, MessageType::DataInvalid);
    answer(map, kReturn, MessageType::UnknownDataId);
    CHECK_FALSE(map.is_unsupported(kReturn));
    answer(map, kReturn, MessageType::UnknownDataId);
    CHECK(map.is_unsupported(kReturn));
    answer(map, kReturn, MessageType::UnknownDataId);
    answer(map, kReturn, MessageType::ReadAck);
    CHECK(map.is_unsupported(kReturn));
}

TEST_CASE("an acknowledge starts the count again") {
    CapabilityMap map(true);
    answer(map, kReturn, MessageType::UnknownDataId);
    answer(map, kReturn, MessageType::UnknownDataId);
    answer(map, kReturn, MessageType::WriteAck);
    CHECK(map.state(kReturn) == Capability::Supported);
    answer(map, kReturn, MessageType::UnknownDataId);
    answer(map, kReturn, MessageType::UnknownDataId);
    CHECK(map.state(kReturn) == Capability::Supported);
}

TEST_CASE("IDs outside the list always count as supported") {
    CapabilityMap map(true);
    for (int i = 0; i < 3; ++i) {
        answer(map, data_id::kStatus, MessageType::UnknownDataId);
    }
    map.quarantine(data_id::kStatus);
    map.release(data_id::kStatus);
    CHECK(map.state(data_id::kStatus) == Capability::Supported);
}

TEST_CASE("quarantine only for supported IDs, release only from quarantine") {
    CapabilityMap map(true);
    map.quarantine(kReturn);
    CHECK(map.state(kReturn) == Capability::Probing);
    map.release(kReturn);
    CHECK(map.state(kReturn) == Capability::Probing);
    answer(map, kReturn, MessageType::ReadAck);
    map.quarantine(kReturn);
    CHECK(map.state(kReturn) == Capability::Quarantined);
    map.release(kReturn);
    CHECK(map.state(kReturn) == Capability::Supported);
}

TEST_CASE("the map survives a restart") {
    CapabilityMap map(true);
    answer(map, kReturn, MessageType::ReadAck);
    map.quarantine(kReturn);
    for (int i = 0; i < 3; ++i) {
        answer(map, data_id::kCapacity, MessageType::UnknownDataId);
    }
    const CapabilityRecord record = {.unsupported = map.mask_of(Capability::Unsupported),
                                     .quarantined = map.mask_of(Capability::Quarantined),
                                     .identity = 0x0B11};
    CHECK(record.quarantined == 0b001);
    CHECK(record.unsupported == 0b100);

    CapabilityMap restored(true);
    for (const std::uint16_t identity : std::array<std::uint16_t, 2>{0, 0x0B11}) {
        CHECK(restored.load(record, identity));
        CHECK(restored.state(kReturn) == Capability::Quarantined);
        CHECK(restored.state(kOutside) == Capability::Probing);
        CHECK(restored.is_unsupported(data_id::kCapacity));
    }
    CHECK(restored.load({.unsupported = 0b100}, 0x0C11));
    CHECK(restored.is_unsupported(data_id::kCapacity));
    CHECK_FALSE(restored.load(record, 0x0C11));
    CHECK_FALSE(restored.is_unsupported(data_id::kCapacity));
}

TEST_CASE("another boiler starts with an empty map") {
    CapabilityMap map(true);
    CHECK(map.load({.unsupported = 0b100}, 0));
    CHECK_FALSE(map.start_again_if_replaced(0, 0x0C11));
    CHECK_FALSE(map.start_again_if_replaced(0x0B11, 0));
    CHECK_FALSE(map.start_again_if_replaced(0x0B11, 0x0B11));
    CHECK(map.is_unsupported(data_id::kCapacity));
    CHECK(map.start_again_if_replaced(0x0B11, 0x0C11));
    CHECK(map.state(data_id::kCapacity) == Capability::Probing);
}

/// A boiler that heats, watched by the health check once per second.
struct HealthTest {
    explicit HealthTest(bool no_quarantine_for_steady_values = true, bool impossible_modulation_proves_nothing = true)
        : capabilities(no_quarantine_for_steady_values), health(impossible_modulation_proves_nothing) {
        for (const std::uint8_t id : CapabilityMap::kIds) {
            answer(capabilities, id, MessageType::ReadAck);
        }
        boiler.flame = true;
        boiler.ch_active = true;
        boiler.flow_c.value = 50.0F;
        boiler.return_c.value = 40.0F;
    }

    void run(int passes) {
        for (int i = 0; i < passes; ++i) {
            health.run(now_ms, boiler, modulation_limit, calibrating, capabilities);
            now_ms += 1000;
        }
    }
    void run_to_next_hour() {
        now_ms += kHourMs;
        run(1);
    }

    std::uint32_t now_ms = 0xFFFF'0000;  // the counter wraps during the test
    BoilerModel boiler;
    CapabilityMap capabilities;
    HealthCheck health;
    std::uint8_t modulation_limit = 100;
    bool calibrating = false;
};

TEST_CASE("health: a return temperature that is always 0 is quarantined, and released when it is good again") {
    HealthTest test;
    test.boiler.return_c.value = 0.5F;
    test.run(60);
    CHECK(test.health.counters().return_zero == 60);
    CHECK(test.capabilities.state(kReturn) == Capability::Supported);
    test.run_to_next_hour();
    CHECK(test.capabilities.state(kReturn) == Capability::Quarantined);
    CHECK(test.health.counters().return_samples == 0);
    test.boiler.return_c.value = 40.0F;
    test.run(60);
    test.run_to_next_hour();
    CHECK(test.capabilities.state(kReturn) == Capability::Supported);
}

TEST_CASE("health: a return temperature equal to the flow is quarantined") {
    HealthTest test;
    test.boiler.return_c.value = 49.6F;
    test.run(60);
    CHECK(test.health.counters().return_mirror == 60);
    test.run_to_next_hour();
    CHECK(test.capabilities.state(kReturn) == Capability::Quarantined);
}

TEST_CASE("health: cold water is no mirror, and too few samples prove nothing") {
    HealthTest test;
    test.boiler.flow_c.value = 1.0F;
    test.boiler.return_c.value = 1.0F;
    test.run(5);
    CHECK(test.health.counters().return_mirror == 0);
    test.boiler.return_c.value = 0.0F;
    test.run(53);
    test.run_to_next_hour();
    CHECK(test.capabilities.state(kReturn) == Capability::Supported);
}

TEST_CASE("health: the return temperature is judged only while heating") {
    HealthTest test;
    test.boiler.dhw_active = true;
    test.run(1);
    test.boiler.dhw_active = false;
    test.boiler.flame = false;
    test.run(1);
    test.boiler.flame = true;
    test.boiler.ch_active = false;
    test.run(1);
    CHECK(test.health.counters().return_samples == 0);
    test.boiler.ch_active = true;
    CHECK(test.capabilities.load({.unsupported = 0b001}, 0));
    test.run(1);
    CHECK(test.health.counters().return_samples == 0);
}

TEST_CASE("D2: a steady outside temperature is not quarantined") {
    HealthTest ours(true);
    HealthTest original(false);
    for (HealthTest* const test : {&ours, &original}) {
        test->boiler.outside_c.value = 7.0F;
        test->run(20);
        test->run_to_next_hour();
    }
    CHECK(ours.capabilities.state(kOutside) == Capability::Supported);
    CHECK(original.capabilities.state(kOutside) == Capability::Quarantined);

    // A quarantine that was stored by the original is dropped too.
    CHECK(ours.capabilities.load({.quarantined = 0b010}, 0));
    CHECK(original.capabilities.load({.quarantined = 0b010}, 0));
    CHECK(ours.capabilities.state(kOutside) == Capability::Probing);
    CHECK(original.capabilities.state(kOutside) == Capability::Quarantined);
}

TEST_CASE("health: an outside temperature that moves is fine, an impossible one is no sample") {
    HealthTest test(false);
    for (int i = 0; i < 20; ++i) {
        test.boiler.outside_c.value = i % 2 == 0 ? 7.0F : 7.25F;
        test.run(1);
    }
    CHECK(test.health.counters().outside_samples == 20);
    test.boiler.outside_c.value = -40.0F;
    test.run(1);
    test.boiler.outside_c.value = 50.0F;
    test.run(1);
    CHECK(test.health.counters().outside_samples == 20);
    test.run_to_next_hour();
    CHECK(test.capabilities.state(kOutside) == Capability::Supported);
}

TEST_CASE("health: the outside temperature of one hour is not compared with that of the hour before") {
    HealthTest test(false);
    test.boiler.outside_c.value = 4.0F;
    test.run(10);
    test.boiler.outside_c.value = 9.0F;
    test.run(10);
    test.run_to_next_hour();
    CHECK(test.capabilities.state(kOutside) == Capability::Supported);
    test.boiler.outside_c.value = 7.0F;
    test.run(20);
    test.run_to_next_hour();
    CHECK(test.capabilities.state(kOutside) == Capability::Quarantined);
}

TEST_CASE("health: the hour ends 3,600,000 ms after the first pass, not before") {
    HealthTest test;
    const std::uint32_t first_ms = test.now_ms;
    test.boiler.return_c.value = 0.0F;
    test.run(70);
    test.now_ms = first_ms + kHourMs - 1;
    test.run(1);
    CHECK(test.capabilities.state(kReturn) == Capability::Supported);
    test.now_ms = first_ms + kHourMs;
    test.run(1);
    CHECK(test.capabilities.state(kReturn) == Capability::Quarantined);
}

void start_burner(HealthTest& test, int times) {
    for (int i = 0; i < times; ++i) {
        test.boiler.flame = false;
        test.run(1);
        test.boiler.flame = true;
        test.run(1);
    }
}

TEST_CASE("D2: burner starts that never change are not quarantined") {
    HealthTest ours(true);
    HealthTest original(false);
    for (HealthTest* const test : {&ours, &original}) {
        start_burner(*test, 5);
        CHECK(test->health.counters().flame_rises == 5);
        test->run_to_next_hour();
    }
    CHECK(ours.capabilities.state(kStarts) == Capability::Supported);
    CHECK(original.capabilities.state(kStarts) == Capability::Quarantined);
}

TEST_CASE("health: burner starts that change start the count again") {
    HealthTest test(false);
    start_burner(test, 4);
    test.boiler.burner_starts = 8;
    start_burner(test, 1);
    CHECK(test.health.counters().flame_rises == 0);
    test.run_to_next_hour();
    CHECK(test.capabilities.state(kStarts) == Capability::Supported);
}

TEST_CASE("health: a boiler that ignores the modulation limit is noticed after five passes") {
    HealthTest test;
    test.modulation_limit = 40;
    test.boiler.modulation_percent = 45;
    test.run(10);
    CHECK(test.health.counters().modulation_ignored_count == 0);
    test.boiler.modulation_percent = 46;
    test.run(4);
    CHECK_FALSE(test.health.counters().modulation_limit_ignored);
    test.calibrating = true;
    test.run(1);
    CHECK(test.health.counters().modulation_ignored_count == 3);
    test.calibrating = false;
    test.run(2);
    CHECK(test.health.counters().modulation_limit_ignored);
    test.run(10);
    test.modulation_limit = 100;
    test.boiler.modulation_percent = 100;
    test.run(15);
    CHECK(test.health.counters().modulation_ignored_count == 0);
    CHECK(test.health.counters().modulation_limit_ignored);
}

TEST_CASE("B108: a modulation above 100 % says nothing about the limit, and the count stands still") {
    HealthTest ours(true, true);
    HealthTest original(true, false);
    for (HealthTest* const test : {&ours, &original}) {
        test->modulation_limit = 50;
        test->boiler.modulation_percent = 100;
        test->run(2);
        CHECK(test->health.counters().modulation_ignored_count == 2);
        test->boiler.modulation_percent = 101;
        test->run(1);
        test->boiler.modulation_percent = 131;
        test->run(9);
    }
    CHECK(ours.health.counters().modulation_ignored_count == 2);
    CHECK_FALSE(ours.health.counters().modulation_limit_ignored);
    CHECK(original.health.counters().modulation_ignored_count == 12);
    CHECK(original.health.counters().modulation_limit_ignored);

    // Without a limit nothing is too high. In the original this value counts down like any other.
    for (HealthTest* const test : {&ours, &original}) {
        test->modulation_limit = 100;
        test->boiler.modulation_percent = 150;
        test->run(4);
        // Nor without a flame. The other findings do not depend on the modulation.
        test->modulation_limit = 50;
        test->boiler.flame = false;
        test->boiler.ch_upper_c = 50;
        test->run(3);
        CHECK(test->health.counters().heat_pump_likely);
        CHECK(test->health.counters().return_samples == 16);
    }
    CHECK(ours.health.counters().modulation_ignored_count == 2);
    CHECK(original.health.counters().modulation_ignored_count == 5);
}

TEST_CASE("health: passes above the modulation limit are counted beyond five, in 8 bits") {
    HealthTest test;
    test.modulation_limit = 40;
    test.boiler.modulation_percent = 46;
    test.run(255);
    CHECK(test.health.counters().modulation_ignored_count == 255);
    test.boiler.modulation_percent = 45;
    test.run(5);
    CHECK(test.health.counters().modulation_ignored_count == 250);
    test.boiler.modulation_percent = 46;
    test.run(6);
    CHECK(test.health.counters().modulation_ignored_count == 0);
    CHECK(test.health.counters().modulation_limit_ignored);
}

TEST_CASE("health: after a reset the boiler may ignore the modulation limit five passes long again") {
    HealthTest test;
    test.modulation_limit = 40;
    test.boiler.modulation_percent = 46;
    test.run(7);
    CHECK(test.health.counters().modulation_limit_ignored);
    test.health.set_modulation_limit_ignored(false);
    CHECK(test.health.counters().modulation_ignored_count == 0);
    test.run(4);
    CHECK_FALSE(test.health.counters().modulation_limit_ignored);
    test.run(1);
    CHECK(test.health.counters().modulation_limit_ignored);
}

TEST_CASE("health: that the boiler ignores the limit can come from outside, the count stays") {
    HealthTest test;
    test.modulation_limit = 40;
    test.boiler.modulation_percent = 46;
    test.run(2);
    test.health.set_modulation_limit_ignored(true);
    CHECK(test.health.counters().modulation_limit_ignored);
    CHECK(test.health.counters().modulation_ignored_count == 2);
}

TEST_CASE("health: a heat pump cools, or has a low highest flow temperature") {
    HealthTest test;
    test.run(1);
    CHECK_FALSE(test.health.counters().heat_pump_likely);
    test.boiler.ch_upper_c = 60;
    test.run(1);
    CHECK(test.health.counters().heat_pump_likely);
    test.boiler.ch_upper_c = 0;
    test.run(1);
    CHECK_FALSE(test.health.counters().heat_pump_likely);
    test.boiler.cooling_supported = true;
    test.run(1);
    CHECK(test.health.counters().heat_pump_likely);
}

}  // namespace
}  // namespace ot3::link
