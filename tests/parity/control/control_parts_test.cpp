// The single parts of spec 01 against the recorded original, with every deviation off.
#include <vector>

#include "control_vectors.h"
#include "original_behaviour.h"
#include "ot3/flow_limits.h"
#include "ot3/heating_band.h"
#include "ot3/ot_answers.h"
#include "ot3/pid.h"
#include "ot3/room_filter.h"

namespace {

using namespace ot3::control;
using ot3::json::Value;
using ot3::test::as_the_original;
using ot3::test::Comparison;
using ot3::test::float_of;
using ot3::test::load_vectors;

PidBounds whole_bounds(const Value& lower, const Value& upper) {
    return {.lower_c = static_cast<float>(lower.number()),
            .upper_c = static_cast<float>(upper.number()),
            .off_at_lower = false};
}

ot3::link::Frame limit_answer(std::uint8_t data_id, std::uint8_t limit_c) {
    return {.type = ot3::link::MessageType::ReadAck, .data_id = data_id, .data = ot3::link::from_high_byte(limit_c)};
}

BoilerLimits limits_of(const ot3::link::BoilerModel& boiler) {
    return {.ch_upper_c = boiler.ch_upper_c, .max_setpoint_c = boiler.max_ch_setpoint_c};
}

TEST_CASE("01-pid.json") {
    Comparison comparison;
    const Value vectors = load_vectors("01-pid.json");
    for (const Value& sequence : vectors["sequences"].items()) {
        Pid pid;
        pid.set_gains({.kp = float_of(sequence["kp"]), .ki = float_of(sequence["ki"])});
        pid.set_bounds(whole_bounds(sequence["lo"], sequence["hi"]));
        pid.set_integral(float_of(sequence["integral"]));
        std::size_t row = 0;
        for (const Value& step : sequence["steps"].items()) {
            comparison.at(sequence["name"].text(), row++);
            const std::string& kind = step[0].text();
            if (kind == "step") {
                comparison.same("output", step[3], pid.step(float_of(step[1]), float_of(step[2])));
            } else if (kind == "bounds") {
                pid.set_bounds(whole_bounds(step[1], step[2]));
            } else {
                REQUIRE(kind == "integral");
                pid.set_integral(float_of(step[1]));
            }
            comparison.same("integral", step[4], pid.integral());
        }
    }
    comparison.finish(8676);
}

TEST_CASE("01-onoff.json") {
    Comparison comparison;
    const Value vectors = load_vectors("01-onoff.json");
    for (const Value& sequence : vectors["sequences"].items()) {
        HeatingBand band(as_the_original());
        const BandSettings settings{.top_k = float_of(sequence["top"]),
                                    .bottom_k = float_of(sequence["bottom"]),
                                    .curve_offset_c = float_of(sequence["offset"]),
                                    .curve_slope = float_of(sequence["slope"])};
        if (sequence["heating"].integer<int>() == 1) {
            (void)band.flow_setpoint(30.0F, 10.0F, 0.0F, settings);  // a cold room, to get it going
            REQUIRE(band.heating());
        }
        std::size_t row = 0;
        for (const Value& step : sequence["steps"].items()) {
            comparison.at(sequence["name"].text(), row++);
            const float flow_c = band.flow_setpoint(float_of(step[0]), float_of(step[1]), float_of(step[2]), settings);
            comparison.same("output", step[3], flow_c);
            comparison.same("state", step[4], band.heating());
        }
    }
    comparison.finish(3078);
}

TEST_CASE("01-filter.json") {
    Comparison comparison;
    const Value vectors = load_vectors("01-filter.json");
    for (const Value& sequence : vectors["sequences"].items()) {
        RoomFilter filter(as_the_original());
        filter.set_factor(float_of(sequence["coefficient"]));
        std::size_t row = 0;
        for (const Value& sample : sequence["samples"].items()) {
            comparison.at(sequence["name"].text(), row++);
            filter.step(float_of(sample[0]));
            comparison.same("filtered room", sample[1], filter.value());
        }
    }
    comparison.finish(1222);
}

TEST_CASE("01-limits.json: settings and flow") {
    const Value vectors = load_vectors("01-limits.json");
    Comparison comparison;
    std::size_t row = 0;
    for (const Value& entry : vectors["settings"].items()) {
        comparison.at("settings", row++);
        FlowLimits limits(as_the_original());
        limits.set_user_limits(float_of(entry[0]), float_of(entry[0]));
        comparison.same("chMax", entry[1], limits.ch_max());
        comparison.same("chMin", entry[2], limits.ch_min());
    }
    row = 0;
    for (const Value& entry : vectors["flow"].items()) {
        comparison.at("flow", row++);
        FlowLimits limits(as_the_original());
        limits.set_user_limits(float_of(entry[1]), float_of(entry[0]));
        ot3::link::BoilerModel boiler;
        ot3::link::evaluate_answer(limit_answer(57, entry[2].integer<std::uint8_t>()), as_the_original(), boiler);
        ot3::link::evaluate_answer(limit_answer(49, entry[3].integer<std::uint8_t>()), as_the_original(), boiler);
        limits.set_boiler_limits(limits_of(boiler));
        comparison.same("cap", entry[5], limits.cap());
        comparison.same("flow", entry[6], limits.apply(float_of(entry[4])));
    }
    comparison.finish(1064);
}

TEST_CASE("01-limits.json: boiler limits") {
    Comparison comparison;
    ot3::link::BoilerModel boiler;
    FlowLimits limits(as_the_original());
    Pid pid;
    std::size_t row = 0;
    const Value vectors = load_vectors("01-limits.json");
    for (const Value& entry : vectors["boiler_limits"].items()) {
        const Value& operation = entry[0];
        const std::string& kind = operation[0].text();
        if (kind == "integral") {
            pid.set_integral(float_of(operation[1]));
        } else if (kind == "chMax") {
            limits.set_user_limits(0.0F, float_of(operation[1]));
        } else if (kind == "answer") {
            const ot3::link::Frame answer{.type = static_cast<ot3::link::MessageType>(operation[1].integer<unsigned>()),
                                          .data_id = operation[2].integer<std::uint8_t>(),
                                          .data = operation[3].integer<std::uint16_t>()};
            ot3::link::evaluate_answer(answer, as_the_original(), boiler);
            if (ot3::link::is_ch_limit_answer(answer)) {
                limits.set_boiler_limits(limits_of(boiler));
                pid.set_bounds(limits.pid_bounds());
            }
        } else {
            REQUIRE(kind == "start");
        }
        comparison.at("boiler_limits " + kind, row++);
        comparison.same("ID 57 limit", entry[1], boiler.max_ch_setpoint_c);
        comparison.same("ID 49 upper", entry[2], boiler.ch_upper_c);
        comparison.same("PID lower", entry[4], static_cast<int>(pid.bounds().lower_c));
        comparison.same("PID upper", entry[5], static_cast<int>(pid.bounds().upper_c));
        comparison.same("integral", entry[6], pid.integral());
        comparison.same("cap", entry[7], limits.cap());
    }
    comparison.finish(132);
}

}  // namespace
