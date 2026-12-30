#include <doctest/doctest.h>

#include <cmath>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>

#include "hybrid_fixes.h"
#include "hybrid_vectors.h"
#include "nothing_known.h"
#include "ot3/hybrid_algorithm.h"

// The whole Hybrid algorithm, step by step, against specs/vectors/04-sequences-*.json (spec 04, section 8). Every field
// of the result is compared after every call, bit for bit; a field that is not listed must not have changed.

namespace {

using namespace ot3::hybrid;
using ot3::json::Value;
using ot3::test::bits;
using ot3::test::flag_of;
using ot3::test::float_of;
using ot3::test::kHybridOriginal;

template <typename Target>
using Setters = std::map<std::string, std::function<void(Target&, const Value&)>, std::less<>>;

template <typename Target>
auto real(float Target::* member) {
    return [member](Target& target, const Value& value) { target.*member = float_of(value); };
}
/// Also for a field that has to be given, Required<bool>.
template <typename Target, typename Flag>
auto truth(Flag Target::* member) {
    return [member](Target& target, const Value& value) { target.*member = flag_of(value); };
}
template <typename Target, typename Integer>
auto whole(Integer Target::* member) {
    return [member](Target& target, const Value& value) { target.*member = value.integer<Integer>(); };
}
auto boiler(float BoilerSample::* member) {
    return [member](Inputs& inputs, const Value& value) { inputs.boiler.*member = float_of(value); };
}
auto boiler(bool BoilerSample::* member) {
    return [member](Inputs& inputs, const Value& value) { inputs.boiler.*member = flag_of(value); };
}

const Setters<Settings>& setting_setters() {
    static const Setters<Settings> kSetters{
        {"flowAtDesign", real(&Settings::flow_at_design_c)},
        {"emitExp", real(&Settings::emitter_exponent)},
        {"outFilterH", real(&Settings::outside_filter_h)},
        {"bldTimeConstH", real(&Settings::building_time_constant_h)},
        {"trimAuth", real(&Settings::trim_limit_k)},
        {"kpBase", real(&Settings::trim_gain)},
        {"minBurnSec", whole(&Settings::min_burn_s)},
        {"minOffSec", whole(&Settings::min_off_s)},
        {"maxCyclesH", whole(&Settings::max_cycles_per_h)},
        {"dmRelease", real(&Settings::release_degree_minutes)},
        {"rampLimit", real(&Settings::ramp_k_per_min)},
        {"condTarget", real(&Settings::condensing_return_c)},
        {"heatLimitD", real(&Settings::heating_limit_k)},
        {"emitterCap", real(&Settings::emitter_cap_c)},
        {"boilerFloor", real(&Settings::boiler_floor_c)},
        {"quickSetback", truth(&Settings::quick_setback)},
        {"frostProt", truth(&Settings::frost_protection)},
        {"pwmLowLoad", truth(&Settings::pulse_at_low_load)},
        {"adaptCurve", truth(&Settings::adapt_curve)},
        {"applType",
         [](Settings& settings, const Value& value) {
             settings.appliance = static_cast<Appliance>(value.integer<std::uint8_t>());
         }},
        {"chMax", real(&Settings::ch_max_c)},
        {"emitBase", real(&Settings::emitter_base_c)},
    };
    return kSetters;
}

const Setters<Inputs>& input_setters() {
    static const Setters<Inputs> kSetters{
        {"room", real(&Inputs::room_c)},
        {"sp", real(&Inputs::target_c)},
        {"out", real(&Inputs::outside_c)},
        {"flow", boiler(&BoilerSample::flow_c)},
        {"ret", boiler(&BoilerSample::return_c)},
        {"mod", boiler(&BoilerSample::modulation_percent)},
        {"minMod", boiler(&BoilerSample::min_modulation_percent)},
        {"hour", whole(&Inputs::hour)},
        {"flame", boiler(&BoilerSample::flame)},
        {"chActive", boiler(&BoilerSample::ch_active)},
        {"dhwActive", boiler(&BoilerSample::hot_water_active)},
        {"sensorBad", truth(&Inputs::sensor_failed)},
        {"enabled", truth(&Inputs::heating_enabled)},
        {"hpLikely", truth(&Inputs::heat_pump_likely)},
        {"lowLoadOk", boiler(&BoilerSample::on_off_control_allowed)},
    };
    return kSetters;
}

/// Throws for a name that is not known, so that nothing in a file is overlooked.
template <typename Target>
void change(Target& target, const Setters<Target>& setters, const Value& changes) {
    for (const auto& [name, value] : changes.members()) {
        setters.at(name)(target, value);
    }
}

using Fields = std::map<std::string, std::uint32_t, std::less<>>;

Fields fields_of(const Result& result) {
    const Decision& decision = result.decision;
    return {{"tset", bits(decision.flow_c)},
            {"ch", decision.heat},
            {"state", static_cast<std::uint32_t>(decision.state)},
            {"tsetFF", bits(result.curve_c)},
            {"trim", bits(result.trim_k)},
            {"outEff", bits(result.outside_now_c)},
            {"outAtt", bits(result.outside_mean_c)},
            {"dm", bits(decision.degree_minutes)},
            {"dutyPct", bits(decision.duty_percent)},
            {"ffAbsent", result.on_fallback},
            {"heatLimited", decision.heating_limited},
            {"coasting", decision.coasting},
            {"condGuard", decision.condensing_guard},
            {"openWindow", result.window_open},
            {"reachAssist", result.reach_assist}};
}

/// The internal values that our code shows. The others of the files are not needed for parity (spec 04, section 8).
Fields visible_state(const Algorithm& algorithm) {
    const LearnedValues learned = algorithm.learned();
    return {{"I", bits(learned.trim_integral_k)},
            {"learnedFlow", bits(learned.design_flow_c)},
            {"steadyFlow", bits(learned.steady_flow_c)},
            {"opv", bits(learned.lowest_flow_c)},
            {"demandHours", bits(learned.demand_hours)},
            {"meanBurn", bits(algorithm.statistics().mean_burn_s())},
            {"below54", bits(algorithm.statistics().cool_return_percent())},
            {"mse", bits(algorithm.statistics().room_error_k())}};
}

std::uint32_t expected_bits(const std::string& name, const Value& value) {
    if (value.type() != Value::Type::String) {
        return value.integer<std::uint32_t>();
    }
    return bits(name == "mse" ? std::sqrt(float_of(value)) : float_of(value));
}

/// Takes the listed values over into `expected`; returns the first name whose value differs from `actual`.
std::optional<std::string> compare(Fields& expected, const Fields& actual, const Value* listed) {
    if (listed != nullptr) {
        for (const auto& [name, value] : listed->members()) {
            expected[name] = expected_bits(name, value);
        }
    }
    for (const auto& [name, value] : actual) {
        const auto found = expected.find(name);
        if (found == expected.end() || found->second != value) {
            return name;
        }
    }
    return std::nullopt;
}

std::optional<LearnedValues> restored_values(const Value& sequence) {
    const Value& restore = sequence["restore"];
    if (restore.is_null()) {
        return std::nullopt;
    }
    return LearnedValues{float_of(restore["learnedFlow"]), float_of(restore["I"]), float_of(restore["steadyFlow"]),
                         float_of(restore["opv"]), float_of(restore["demandHours"])};
}

struct Replay {
    long calls = 0;
    std::string difference;  ///< empty = none
};

/// The algorithm with the settings and inputs of a sequence.
struct Player {
    Player(const Value& sequence, const HybridDeviations& deviations)
        : settings(settings_of(sequence)), algorithm(settings, deviations) {
        if (const auto values = restored_values(sequence)) {
            algorithm.restore(*values);
        }
        inputs.now_ms = sequence["start"].integer<std::uint32_t>();
    }

    /// Returns how many calls follow, none after new settings.
    long take_over(const Value& step) {
        if (const Value* changes = step.find("config")) {
            change(settings, setting_setters(), *changes);
            algorithm.apply(settings);
            return 0;
        }
        if (const Value* changes = step.find("in")) {
            change(inputs, input_setters(), *changes);
        }
        return step.has("n") ? step["n"].integer<std::int32_t>() : 1;
    }

    const ot3::hybrid::Result& call(const Value& step) {
        // Can be negative: the clock is counted modulo 2^32.
        inputs.now_ms = inputs.now_ms + static_cast<std::uint32_t>(step["ms"].integer<std::int64_t>());
        return algorithm.step(inputs);
    }

    Settings settings;
    Algorithm algorithm;
    Inputs inputs = ot3::test::kNoInputs;

private:
    static Settings settings_of(const Value& sequence) {
        Settings settings;
        change(settings, setting_setters(), sequence["config"]);
        return settings;
    }
};

Replay replay(const Value& sequence) {
    Player player(sequence, kHybridOriginal);
    const Algorithm& algorithm = player.algorithm;
    Fields expected;
    Fields expected_inner;
    Replay run;
    const auto differs = [&run](const std::string& name) {
        run.difference = name + " in call " + std::to_string(run.calls);
        return run;
    };
    for (const Value& step : sequence["steps"].items()) {
        const long calls = player.take_over(step);
        for (long i = 0; i < calls; ++i) {
            ++run.calls;
            if (const auto name = compare(expected, fields_of(player.call(step)), step.find("out"))) {
                return differs(*name);
            }
        }
        if (const Value* inner = step.find("inner")) {
            if (const auto name = compare(expected_inner, visible_state(algorithm), inner)) {
                return differs(*name);
            }
        }
    }
    if (const auto name = compare(expected_inner, visible_state(algorithm), &sequence["end"])) {
        return differs(*name + " at the end");
    }
    if (const Value* statistics = sequence.find("stats")) {
        // The original counts everything in the first of 24 counters (spec 04, H7).
        if (algorithm.statistics().starts() != (*statistics)["starts"][0].integer<std::uint16_t>() ||
            algorithm.statistics().burn_minutes() != (*statistics)["minutes"][0].integer<std::uint16_t>()) {
            return differs("statistics at the end");
        }
    }
    return run;
}

void replay_file(const std::string& file, std::size_t sequences, long calls) {
    const Value vectors = ot3::test::load_vectors(file);
    long replayed = 0;
    for (const Value& sequence : vectors["data"].items()) {
        CAPTURE(sequence["name"].text());
        const Replay run = replay(sequence);
        CHECK(run.difference == "");
        replayed += run.calls;
    }
    CHECK(vectors["data"].size() == sequences);
    CHECK(replayed == calls);
}

TEST_CASE("sequences of ordinary operation") {
    replay_file("04-sequences-normal.json", 16, 47778);
}

TEST_CASE("sequences with the faults of the original") {
    replay_file("04-sequences-faults.json", 24, 99907);
}

/// The setpoint at the end of a sequence with these fixes.
float last_flow(const Value& sequence, const HybridDeviations& deviations) {
    Player player(sequence, deviations);
    float flow_c = kNoValue;
    for (const Value& step : sequence["steps"].items()) {
        const long calls = player.take_over(step);
        for (long i = 0; i < calls; ++i) {
            flow_c = flow_setpoint(player.call(step).decision);
        }
    }
    return flow_c;
}

TEST_CASE("B72: after the night of K22 the setpoint is almost as high as without the night") {
    const Value vectors = ot3::test::load_vectors("04-sequences-faults.json");
    float night_c = kNoValue;
    float control_c = kNoValue;
    for (const Value& sequence : vectors["data"].items()) {
        if (sequence["name"].text() == "K22 night setback, then a setpoint rise") {
            CHECK(last_flow(sequence, kHybridOriginal) < 33.0F);
            night_c = last_flow(sequence, HybridDeviations{});
        } else if (sequence["name"].text() == "K22 control: same rise without the night") {
            control_c = last_flow(sequence, HybridDeviations{});
        }
    }
    CHECK(night_c > 37.0F);
    CHECK(std::fabs(night_c - control_c) < 2.0F);
}

TEST_CASE("random settings and jumping inputs") {
    replay_file("04-sequences-random.json", 60, 9600);
}

TEST_CASE("rules that no other sequence decides") {
    replay_file("04-sequences-review.json", 10, 8925);
}

}  // namespace
