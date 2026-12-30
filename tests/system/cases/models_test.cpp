// The house, the boiler and the sensors behave like the ones they stand for.
#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <optional>
#include <vector>

#include "boiler.h"
#include "house.h"
#include "ot_word.h"
#include "sensors.h"
#include "stm32.h"

namespace ot3::sim {
namespace {

constexpr double kRoomC = 20.0;

void ask(Boiler& boiler, const Knobs& knobs, bool heating, double flow_c, bool hot_water = false) {
    const auto request = static_cast<std::uint8_t>((heating ? 1 : 0) | (hot_water ? 2 : 0));
    const Word status{.type = WordType::ReadData, .id = 0, .data = bytes(request, 0)};
    const Word setpoint{.type = WordType::WriteData, .id = 1, .data = f88(flow_c)};
    static_cast<void>(boiler.answer(pack(status), 0, knobs, 0.0));
    static_cast<void>(boiler.answer(pack(setpoint), 0, knobs, 0.0));
}

/// Runs the boiler second by second in a room of constant temperature.
template <typename Look>
void run_boiler(Boiler& boiler, const Knobs& knobs, std::int64_t from_ms, std::int64_t to_ms, const Look& look) {
    for (std::int64_t t = from_ms; t < to_ms; t += kSecondMs) {
        boiler.advance(t, 1.0, kRoomC, knobs);
        look(t);
    }
}

TEST_CASE("boiler: cut-out 5 K above the setpoint, then its own waiting time") {
    Knobs knobs;
    knobs.set(Knob::BoilerWaitS, 480);
    Boiler boiler{knobs};
    ask(boiler, knobs, true, 40.0);
    double highest_c = 0.0;
    std::int64_t stopped_ms = -1;
    std::int64_t again_ms = -1;
    run_boiler(boiler, knobs, 0, 3 * kHourMs, [&](std::int64_t t) {
        highest_c = std::max(highest_c, boiler.flow_c());
        if (stopped_ms < 0 && t > kMinuteMs && !boiler.flame()) {
            stopped_ms = t;
        }
        if (stopped_ms >= 0 && again_ms < 0 && boiler.flame()) {
            again_ms = t;
        }
    });
    CHECK(highest_c == doctest::Approx(45.0).epsilon(0.01));
    CHECK(again_ms - stopped_ms >= 8 * kMinuteMs);
    CHECK(again_ms - stopped_ms < 40 * kMinuteMs);
}

TEST_CASE("boiler: a setpoint below its lowest one counts as that") {
    Knobs knobs;
    knobs.set(Knob::BoilerLowestC, 40);
    Boiler boiler{knobs};
    ask(boiler, knobs, true, 20.0);
    double highest_c = 0.0;
    run_boiler(boiler, knobs, 0, kHourMs, [&](std::int64_t) { highest_c = std::max(highest_c, boiler.flow_c()); });
    CHECK(highest_c == doctest::Approx(45.0).epsilon(0.01));
}

TEST_CASE("boiler: at the lowest flame the water settles where the radiators give off that power") {
    for (const BoilerType& type : kBoilerTypes) {
        CAPTURE(type.name);
        Scenario scenario;
        choose_boiler(scenario, type);
        Knobs knobs;
        for (const Event& event : scenario.events) {
            knobs.set(event.knob, event.value);
        }
        knobs.set(Knob::BoilerMaxC, 90);
        knobs.set(Knob::BoilerUpperC, 90);
        Boiler boiler{knobs};
        // 7 kW at 50 K above the room, with the exponent 1.3; the flow is warmer than the mean by half of the spread.
        const double lowest_w = type.lowest_kw * 1000.0;
        const double settles_c = kRoomC + 50.0 * std::pow(lowest_w / 7000.0, 1.0 / 1.3) + lowest_w / 1160.0 / 2.0;
        ask(boiler, knobs, true, std::min(settles_c, 90.0) - 1.0);
        bool went_out = false;
        run_boiler(boiler, knobs, 0, 6 * kHourMs,
                   [&](std::int64_t t) { went_out = went_out || (t > kMinuteMs && !boiler.flame()); });
        if (settles_c < 90.0) {
            CHECK_FALSE(went_out);
            CHECK(boiler.flow_c() == doctest::Approx(settles_c).epsilon(0.01));
            CHECK(boiler.burner_starts() == 1);
        } else {
            CHECK(went_out);  // much too large: it can never burn all the time
        }
    }
}

TEST_CASE("boiler: hot water goes first, and heating goes on after it") {
    const Knobs knobs;
    Boiler boiler{knobs};
    ask(boiler, knobs, true, 60.0, true);
    boiler.draw_hot_water(10 * kMinuteMs);
    run_boiler(boiler, knobs, 0, 10 * kMinuteMs, [](std::int64_t) {});
    CHECK(boiler.flame());
    CHECK(boiler.flow_c() == doctest::Approx(60.0).epsilon(0.03));  // hot water of 55 C, not the radiators
    const Word status = unpack(boiler.answer(0x00000300U, 0, knobs, 0.0));
    CHECK(status.low() == 0x0C);  // hot water and flame, no heating
    run_boiler(boiler, knobs, 10 * kMinuteMs, 40 * kMinuteMs, [](std::int64_t) {});
    CHECK(boiler.flow_c() > 50.0);
}

TEST_CASE("boiler: no heating without a request, with a fault, or with a limit below") {
    Knobs knobs;
    Boiler boiler{knobs};
    bool burned = false;
    const auto look = [&](std::int64_t) { burned = burned || boiler.flame(); };
    ask(boiler, knobs, false, 60.0);
    run_boiler(boiler, knobs, 0, kHourMs, look);
    CHECK_FALSE(burned);
    ask(boiler, knobs, true, 60.0);
    knobs.set(Knob::BoilerFault, 1);
    run_boiler(boiler, knobs, kHourMs, 2 * kHourMs, look);
    CHECK_FALSE(burned);
    CHECK((unpack(boiler.answer(0x00000300U, 0, knobs, 0.0)).low() & 1U) == 1U);
    knobs.set(Knob::BoilerFault, 0);
    const Word limit{.type = WordType::WriteData, .id = 57, .data = f88(10.0)};
    static_cast<void>(boiler.answer(pack(limit), 0, knobs, 0.0));
    run_boiler(boiler, knobs, 2 * kHourMs, 3 * kHourMs, look);
    CHECK_FALSE(burned);  // B17: a written limit of 10 leaves the house cold
}

TEST_CASE("boiler: a silent thermostat is forgotten or not, as set") {
    for (const bool forgets : {false, true}) {
        CAPTURE(forgets);
        Knobs knobs;
        knobs.set(Knob::BoilerForgets, forgets ? 1 : 0);
        Boiler boiler{knobs};
        ask(boiler, knobs, true, 70.0);
        run_boiler(boiler, knobs, 0, 5 * kMinuteMs, [](std::int64_t) {});
        CHECK(boiler.flame() == !forgets);
    }
}

TEST_CASE("boiler: answers of a full and of a simple one") {
    Knobs knobs;
    Boiler boiler{knobs};
    const auto read = [&](std::uint8_t id) {
        return unpack(boiler.answer(pack({.type = WordType::ReadData, .id = id, .data = 0}), 0, knobs, -7.5));
    };
    CHECK(from_f88(read(27).data) == doctest::Approx(-7.5));
    CHECK(read(49).high() == 80);
    CHECK(read(100).type == WordType::UnknownDataId);
    knobs.set(Knob::BoilerOutside, 1);
    CHECK(read(27).data == 0);
    CHECK(read(27).type == WordType::ReadAck);
    knobs.set(Knob::BoilerOutside, 2);
    CHECK(read(27).type == WordType::DataInvalid);
    knobs.set(Knob::BoilerOutside, 3);
    CHECK(read(27).type == WordType::UnknownDataId);
    knobs.set(Knob::BoilerSimple, 1);
    CHECK(read(49).type == WordType::UnknownDataId);
    CHECK(read(25).type == WordType::ReadAck);
}

TEST_CASE("house: loses heat to the outside and gains it from the radiators") {
    House cold{20.0};
    House warm{20.0};
    House windy{20.0};
    const Weather frost{.outside_c = -10.0, .sun_w = 0.0};
    for (int i = 0; i < 6 * 3600; ++i) {
        cold.advance(1.0, {.heating_w = 0.0, .weather = frost, .loss_w_per_k = 130.0, .window_open = false});
        warm.advance(1.0, {.heating_w = 4500.0, .weather = frost, .loss_w_per_k = 130.0, .window_open = false});
        windy.advance(1.0, {.heating_w = 0.0, .weather = frost, .loss_w_per_k = 130.0, .window_open = true});
    }
    CHECK(cold.air_c() < 18.5);
    CHECK(cold.air_c() > 14.0);
    CHECK(warm.air_c() > 20.5);
    CHECK(windy.air_c() < cold.air_c() - 2.0);
}

std::vector<std::optional<Reading>> twenty_minutes_of(SensorFault fault) {
    Thermometer sensor{4, Stream::Builtin, {.noise_k = 0.05, .step_k = 0.1}};
    std::vector<std::optional<Reading>> all;
    for (std::int64_t t = 0; t < 20 * kMinuteMs; t += kSecondMs) {
        all.push_back(sensor.read(t, 15.0 + 3.0 * static_cast<double>(t) / static_cast<double>(kHourMs), fault));
    }
    return all;
}

TEST_CASE("sensors: every fault does what its name says") {
    const auto wrong = [](SensorFault fault) {
        return std::ranges::count_if(twenty_minutes_of(fault), [](const auto& r) { return r && r->is_wrong; });
    };
    const auto silent = [](SensorFault fault) {
        return std::ranges::count_if(twenty_minutes_of(fault), [](const auto& r) { return !r.has_value(); });
    };
    CHECK(wrong(SensorFault::None) == 0);
    CHECK(silent(SensorFault::None) == 0);
    CHECK(silent(SensorFault::Silent) == 1200);
    CHECK(silent(SensorFault::Flaps) == 600);
    CHECK(wrong(SensorFault::Zero) == 1200);
    CHECK(wrong(SensorFault::Spikes) > 20);
    CHECK(wrong(SensorFault::Spikes) < 120);
    const auto frozen = twenty_minutes_of(SensorFault::Frozen);
    CHECK(frozen.front()->value_c == frozen.back()->value_c);
    const auto good = twenty_minutes_of(SensorFault::None);
    CHECK(good.back()->value_c > good.front()->value_c + 0.7F);
}

TEST_CASE("senders: period, delay and losses") {
    Sender sender{9, Stream::PushedRoom, {.noise_k = 0.0, .step_k = 0.1}};
    const SendingRules rules{.period_ms = kMinuteMs, .loss_percent = 25.0, .longest_delay_ms = 3 * kSecondMs};
    int arrived = 0;
    for (std::int64_t t = 0; t < 10 * kHourMs; t += 100) {
        if (sender.poll(t, 20.0, SensorFault::None, rules)) {
            ++arrived;
            CHECK(t % kMinuteMs <= 3 * kSecondMs);
        }
    }
    CHECK(arrived > 400);
    CHECK(arrived < 500);
}

struct LineResult {
    std::uint32_t word = 0;
    bool any_bytes = false;
    bool boiler_heard = false;
};

LineResult ask_through(LineFault fault, std::int64_t wait_ms) {
    Knobs knobs;
    knobs.set(Knob::Line, static_cast<double>(fault));
    Boiler boiler{knobs};
    Stm32 stm32{1};
    std::vector<std::uint8_t> request;
    append_frame(request, frame_id::kOpenThermRequest, little_endian(0x00000300U));
    stm32.take(request, 0, boiler, knobs, 0.0);
    REQUIRE(stm32.words().size() == 1);
    std::vector<std::uint8_t> bytes;
    const std::uint32_t word = stm32.deliver(wait_ms, bytes);
    return {.word = word, .any_bytes = !bytes.empty(), .boiler_heard = boiler.heating_requested()};
}

TEST_CASE("STM32: line faults") {
    CHECK_FALSE(ask_through(LineFault::None, 100).any_bytes);
    CHECK(unpack(ask_through(LineFault::None, 300).word).type == WordType::ReadAck);
    CHECK_FALSE(ask_through(LineFault::Cut, 900).any_bytes);
    CHECK(ask_through(LineFault::Cut, 1000).any_bytes);
    CHECK(ask_through(LineFault::Cut, 1000).word == 0);
    CHECK_FALSE(ask_through(LineFault::Cut, 1000).boiler_heard);
    CHECK(ask_through(LineFault::NoWayBack, 1000).boiler_heard);
    CHECK(ask_through(LineFault::NoWayBack, 1000).word == 0);
}

}  // namespace
}  // namespace ot3::sim
