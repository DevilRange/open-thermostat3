#include "ot3/optimum_start.h"

#include <doctest/doctest.h>

#include <bit>
#include <map>
#include <string>

#include "vectors.h"

namespace {

using namespace ot3::test;
using ot3::schedule::lead_minutes;
using ot3::schedule::learned_rate;
using ot3::schedule::OptimumStart;

/// The bits of a number written like "42294817=42.3204".
std::uint32_t bits_of(const ot3::json::Value& value) {
    const std::string& text = value.text();
    return hexadecimal(std::string_view(text).substr(0, text.find('=')));
}

float float_of(const ot3::json::Value& value) {
    return std::bit_cast<float>(bits_of(value));
}

float single(const ot3::json::Value& value) {
    return static_cast<float>(value.number());
}

TEST_CASE("03-schedule.json: minutes of an early start") {
    const auto vectors = load_vectors("03-schedule.json");
    REQUIRE(vectors["optimum_start_minutes"]["rows"].size() == 115);
    for (const auto& row : vectors["optimum_start_minutes"]["rows"].items()) {
        const float minutes = lead_minutes(single(row[0]), single(row[1]), single_or_nan(row[2]), single(row[3]));
        CHECK(static_cast<double>(minutes) == doctest::Approx(row[4].number()).epsilon(1e-5));
    }
}

TEST_CASE("03-schedule.json: learning") {
    const auto vectors = load_vectors("03-schedule.json");
    REQUIRE(vectors["optimum_start_learning"]["rows"].size() == 24);
    for (const auto& row : vectors["optimum_start_learning"]["rows"].items()) {
        CAPTURE(row[0].number());
        CAPTURE(row[1].number());
        CHECK(static_cast<double>(learned_rate(single(row[0]), single(row[1]))) ==
              doctest::Approx(row[2].number()).epsilon(1e-6));
    }
}

TEST_CASE("04-stages.json: preheat, bit by bit") {
    const auto vectors = load_vectors("04-stages.json");
    const auto& rows = vectors["data"]["preheat"]["rows"].items();
    REQUIRE(rows.size() == 80);
    for (const auto& row : rows) {
        const float rate = float_of(row[0]);
        const float minutes = lead_minutes(rate, float_of(row[1]), float_of(row[2]), float_of(row[3]));
        CHECK(std::bit_cast<std::uint32_t>(minutes) == bits_of(row[4]));
        CHECK(std::bit_cast<std::uint32_t>(learned_rate(rate, float_of(row[5]))) == bits_of(row[6]));
    }
}

TEST_CASE("04-services.json: optimum start, bit by bit") {
    constexpr std::int64_t kCheckEveryS = 20;
    const auto vectors = load_vectors("04-services.json");
    REQUIRE(vectors["data"]["optimum start"]["runs"].size() == 30);
    for (const auto& run : vectors["data"]["optimum start"]["runs"].items()) {
        OptimumStart optimum_start(float_of(run["preheatMinPerK"]), false);
        const float target_c = float_of(run["target"]);
        OptimumStart::Input input{.enabled = flag_of(run["optStart"]),
                                  .now_s = 0,
                                  .next = {.unix_s = run["nextPoint"].integer<std::int64_t>(), .value_c = target_c},
                                  .target_c = target_c,
                                  .setpoint_c = float_of(run["setpoint"]),
                                  .room_c = 0.0F,
                                  .outside_c = float_of(run["outside"]),
                                  .most_minutes = run["maxPreheatMin"].integer<std::int32_t>()};
        for (const auto& step : run["steps"].items()) {
            const auto second = step[0].integer<std::int64_t>();
            CAPTURE(second);
            // Calls that are not listed changed nothing; they had the values of the one before.
            for (input.now_s += kCheckEveryS; input.now_s < second; input.now_s += kCheckEveryS) {
                CHECK_FALSE(optimum_start.check(input));
            }
            input.room_c = float_of(step[1]);
            if (!step[2].is_null()) {
                input.setpoint_c = float_of(step[2]);
            }
            const bool raised = optimum_start.check(input);
            CHECK(raised == flag_of(step[3]));
            CHECK(optimum_start.running() == flag_of(step[4]));
            CHECK(std::bit_cast<std::uint32_t>(optimum_start.minutes_per_k()) == bits_of(step[5]));
            if (raised) {
                input.setpoint_c = target_c;
            }
        }
    }
}

}  // namespace
