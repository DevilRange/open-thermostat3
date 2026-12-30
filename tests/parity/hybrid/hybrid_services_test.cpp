#include <doctest/doctest.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include "hybrid_fixes.h"
#include "hybrid_vectors.h"
#include "nothing_known.h"
#include "ot3/hybrid_algorithm.h"
#include "ot3/hybrid_inputs.h"
#include "ot3/hybrid_low_power.h"

// What surrounds the algorithm (spec 04b) against specs/vectors/04-services.json. Tables that belong to other modules:
// "outside from the boiler", "K07 outside before the first value", "integral set and reported" and the PID rows of
// "K26 ..." (spec 01); "plausibility" and "capability map ..." (spec 02); "DHW boost" (specs 01 and 02); "optimum
// start" (schedule).

namespace {

using namespace ot3::hybrid;
using ot3::json::Value;
using ot3::test::bits;
using ot3::test::flag_of;
using ot3::test::float_of;
using ot3::test::kHybridOriginal;

const Value& service(std::string_view name) {
    static const Value kFile = ot3::test::load_vectors("04-services.json");
    return kFile["data"][name];
}

TEST_CASE("input sample") {
    int number = 0;
    for (const auto& row :
         ot3::test::rows_of(service("input sample"),
                            "flow, ret, retStatus, modulation, capacity, minMod, hour, id3bit4, flame, ch, dhw, "
                            "-> flow, ret, mod, minMod, hour, flame, chActive, dhwActive, lowLoadOk",
                            150)) {
        BoilerReadings readings{};
        readings.flow_c = float_of(row[0]);
        readings.return_c = float_of(row[1]);
        readings.return_usable = row[2].integer<int>() <= 1;  // 0 P, 1 S, 2 U, 3 Q
        readings.modulation_percent = row[3].integer<std::uint8_t>();
        readings.capacity_kw = row[4].integer<std::uint8_t>();
        readings.min_modulation_percent = row[5].integer<std::uint8_t>();
        readings.pump_control_off = flag_of(row[7]);
        readings.flame = flag_of(row[8]);
        readings.ch_active = flag_of(row[9]);
        readings.hot_water_active = flag_of(row[10]);
        const BoilerSample sample = boiler_sample(readings);
        ++number;
        CAPTURE(number);
        CHECK(bits(sample.flow_c) == bits(float_of(row[11])));
        CHECK(bits(sample.return_c) == bits(float_of(row[12])));
        CHECK(bits(sample.modulation_percent) == bits(float_of(row[13])));
        CHECK(bits(sample.min_modulation_percent) == bits(float_of(row[14])));
        CHECK(static_cast<std::int8_t>(row[6].integer<std::uint8_t>()) == row[15].integer<std::int8_t>());
        CHECK(sample.flame == flag_of(row[16]));
        CHECK(sample.ch_active == flag_of(row[17]));
        CHECK(sample.hot_water_active == flag_of(row[18]));
        CHECK(sample.on_off_control_allowed == flag_of(row[19]));
    }
}

// Columns: learnedFlow, I, preheatMinPerK, steadyFlow, opv, demandHours. The third belongs to the schedule.
LearnedValues learned_values(const Value& list) {
    return {float_of(list[0]), float_of(list[1]), float_of(list[3]), float_of(list[4]), float_of(list[5])};
}

void check_learned(const Algorithm& algorithm, const Value& list) {
    const LearnedValues actual = algorithm.learned();
    const LearnedValues expected = learned_values(list);
    CHECK(bits(actual.design_flow_c) == bits(expected.design_flow_c));
    CHECK(bits(actual.trim_integral_k) == bits(expected.trim_integral_k));
    CHECK(bits(actual.steady_flow_c) == bits(expected.steady_flow_c));
    CHECK(bits(actual.lowest_flow_c) == bits(expected.lowest_flow_c));
    CHECK(bits(actual.demand_hours) == bits(expected.demand_hours));
}

TEST_CASE("learned values: restore and reset") {
    int number = 0;
    for (const auto& row :
         ot3::test::rows_of(service("learned values: restore and reset"),
                            "first restore of learnedFlow I preheatMinPerK steadyFlow opv demandHours, values then, "
                            "second restore on top, values then, values after \"reset\", id14Ignored after \"reset\" "
                            "(1 before)",
                            12)) {
        ++number;
        CAPTURE(number);
        Algorithm algorithm(Settings{}, kHybridOriginal);
        algorithm.restore(learned_values(row[0]));
        check_learned(algorithm, row[1]);
        algorithm.restore(learned_values(row[2]));
        check_learned(algorithm, row[3]);
        algorithm.reset_learned();
        check_learned(algorithm, row[4]);
    }
}

TEST_CASE("K26: the integral moves while heating is off") {
    int rows = 0;
    for (const auto& row : ot3::test::rows_of(service("K26 integral while heating is off"),
                                              "heatingAlgorithm, heating enabled, reported integral after 1 s, "
                                              "30 min, 2 h, 4 h, PID state touched",
                                              4)) {
        constexpr int kHybrid = 3;
        if (row[0].integer<int>() != kHybrid) {
            continue;
        }
        ++rows;
        Algorithm algorithm(Settings{}, kHybridOriginal);
        Inputs inputs = ot3::test::kNoInputs;
        inputs.target_c = 20.0F;
        inputs.room_c = 21.0F;
        inputs.outside_c = 5.0F;
        inputs.heating_enabled = flag_of(row[1]);
        const auto run_until = [&](std::uint32_t second) {
            while (inputs.now_ms < second * 1000) {
                inputs.now_ms = inputs.now_ms + 1000;
                algorithm.step(inputs);
            }
            return bits(algorithm.learned().trim_integral_k);
        };
        CHECK(run_until(1) == bits(float_of(row[2])));
        CHECK(run_until(1800) == bits(float_of(row[3])));
        CHECK(run_until(7200) == bits(float_of(row[4])));
        CHECK(run_until(14400) == bits(float_of(row[5])));
    }
    CHECK(rows == 2);
}

constexpr ModulationLimit kLimitBefore{90, false};

void check_limit(const ModulationLimit& limit, const Value& expected) {
    CHECK(limit.max_percent == expected["maxMod"].integer<std::uint8_t>());
    CHECK(limit.always_sent == flag_of(expected["alwaysId14"]));
}

struct CalibrationRun {
    LowPower low_power{kHybridOriginal};
    ModulationLimit limit = kLimitBefore;
    CalibrationInput input{};
    CalibrationStep last = CalibrationStep::Running;
    std::uint32_t seconds = 0;  ///< until the end
};

void run_calibration(CalibrationRun& run, const Value& vector) {
    const bool link_fails = vector["name"].text() == "link lost after 100 s";
    for (const Value& step : vector["steps"].items()) {
        if (const Value* started = step.find("started")) {
            CHECK(run.low_power.start_calibration(run.input, false, run.limit) == flag_of(*started));
            check_limit(run.limit, step);
            continue;
        }
        if (const Value* in = step.find("in")) {
            run.input.flame = in->has("flame") ? flag_of((*in)["flame"]) : run.input.flame;
            run.input.modulation_percent =
                in->has("mod") ? (*in)["mod"].integer<std::uint8_t>() + 0.0F : run.input.modulation_percent;
            run.input.flow_c = in->has("flow") ? float_of((*in)["flow"]) : run.input.flow_c;
        }
        const int repeat = step.has("n") ? step["n"].integer<int>() : 1;
        for (int i = 0; i < repeat; ++i) {
            REQUIRE(run.last == CalibrationStep::Running);  // the vector ends with the calibration
            run.input.now_ms = run.input.now_ms + step["ms"].integer<std::uint32_t>();
            ++run.seconds;
            // The last answer comes after 100 s, and the link counts as lost after 60 s without one.
            run.input.link_lost = link_fails && run.seconds > 160;
            run.last = run.low_power.step_calibration(run.input, run.limit);
        }
    }
}

TEST_CASE("calibration of the lowest power") {
    int runs = 0;
    int start_only = 0;
    for (const Value& vector : service("calibration").items()) {
        CAPTURE(vector["name"].text());
        CalibrationRun run;
        run.input.now_ms = 1000;
        if (!vector.has("steps")) {
            ++start_only;
            run.input.link_lost = vector["name"].text() == "refused: link lost";
            const bool ignored = vector["name"].text() == "refused: ID 14 ignored";
            CHECK(run.low_power.start_calibration(run.input, ignored, run.limit) == flag_of(vector["started"]));
            continue;
        }
        ++runs;
        run_calibration(run, vector);
        const Value& end = vector["end"];
        CHECK_FALSE(run.low_power.calibrating());
        CHECK(run.seconds == end["after_s"].integer<std::uint32_t>());
        CHECK(bits(run.low_power.lowest_flow_c()) == bits(float_of(end["opv"])));
        CHECK((run.last == CalibrationStep::Found) == known(float_of(end["opv"])));
        CHECK((run.last == CalibrationStep::LimitIgnored) == flag_of(end["id14Ignored"]));
        check_limit(run.limit, end);
    }
    CHECK(runs == 6);
    CHECK(start_only == 3);
}

void check_modulation_hold(const Value& table, std::size_t count) {
    constexpr float kFlowBefore = 44.0F;
    constexpr float kChMax = 60.0F;
    LowPower low_power(kHybridOriginal);
    ModulationLimit limit = kLimitBefore;
    int number = 0;
    for (const auto& row : ot3::test::rows_of(table,
                                              "settings written before the call [max modulation, always send ID 14], "
                                              "wanted, flow (44 before), max modulation, always send ID 14, "
                                              "pwmId14Hold",
                                              count)) {
        if (!row[0].is_null()) {
            limit = {row[0][0].integer<std::uint8_t>(), flag_of(row[0][1])};
        }
        const bool held = low_power.hold_while_pulsing(flag_of(row[1]), limit);
        ++number;
        CAPTURE(number);
        CHECK(held == flag_of(row[5]));
        CHECK(bits(held ? kChMax : kFlowBefore) == bits(float_of(row[2])));
        CHECK(limit.max_percent == row[3].integer<std::uint8_t>());
        CHECK(limit.always_sent == flag_of(row[4]));
    }
}

TEST_CASE("maximum modulation 0 while pulsing") {
    check_modulation_hold(service("maximum modulation 0 while pulsing"), 60);
}

TEST_CASE("maximum modulation 0 while pulsing: a limit written in between is lost") {
    const Value file = ot3::test::load_vectors("04-services-review.json");
    check_modulation_hold(file["data"]["maximum modulation 0 while pulsing"], 11);
}

}  // namespace
