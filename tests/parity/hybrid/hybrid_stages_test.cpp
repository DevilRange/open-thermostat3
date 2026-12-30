#include <doctest/doctest.h>

#include <cstdint>

#include "hybrid_vectors.h"
#include "ot3/hybrid_condensing.h"
#include "ot3/hybrid_curve.h"
#include "ot3/hybrid_fallback.h"
#include "ot3/hybrid_math.h"
#include "ot3/hybrid_outside.h"
#include "ot3/hybrid_pow.h"
#include "ot3/hybrid_pulse.h"
#include "ot3/hybrid_trim.h"

// Single stages of the Hybrid algorithm against specs/vectors/04-stages.json and 04-stages-review.json.
// Not here: "preheat", which belongs to the schedule (spec 04b, 4.3).

namespace {

using namespace ot3::hybrid;
using ot3::test::bits;
using ot3::test::float_of;

const ot3::json::Value& stage(std::string_view name) {
    static const ot3::json::Value kFile = ot3::test::load_vectors("04-stages.json");
    return kFile["data"][name];
}

TEST_CASE("pow") {
    for (const auto& row : ot3::test::rows_of(stage("pow"), "x, y, result", 304)) {
        CAPTURE(row[0].text());
        CAPTURE(row[1].text());
        CHECK(bits(curve_power(float_of(row[0]), float_of(row[1]))) == bits(float_of(row[2])));
    }
}

TEST_CASE("exponential filter") {
    for (const auto& row : ot3::test::rows_of(stage("ema"), "v, tau, x, dt, v after", 63)) {
        float value = float_of(row[0]);
        filter(value, float_of(row[1]), float_of(row[2]), float_of(row[3]));
        CAPTURE(row[0].text());
        CHECK(bits(value) == bits(float_of(row[4])));
    }
}

TEST_CASE("flow curve") {
    int number = 0;
    for (const auto& row :
         ot3::test::rows_of(stage("curve"), "sp, f1, f2, flowAtDesign, learnedFlow, emitExp, result", 153)) {
        const float learned = float_of(row[4]);
        const float design = known(learned) ? learned : float_of(row[3]);
        const float outside = OutsideFilter(float_of(row[1]), float_of(row[2])).current_c();
        ++number;
        CAPTURE(number);
        CHECK(bits(flow_curve({float_of(row[0]), outside, design, float_of(row[5])})) == bits(float_of(row[6])));
    }
}

TEST_CASE("trim: update") {
    int number = 0;
    for (const auto& row :
         ot3::test::rows_of(stage("trim update"),
                            "trimAuth, kpBase, trimKd, I, r1, r2, err, curve, sp, rate, dt, inhibit, result, I after, "
                            "gain after, r1 after, r2 after",
                            200)) {
        constexpr float kGainBefore = 2.0F;
        Trim trim({float_of(row[3]), kGainBefore, float_of(row[4]), float_of(row[5])});
        const TrimTuning tuning{float_of(row[0]), float_of(row[1]), float_of(row[2])};
        const TrimInput input{
            float_of(row[6]),  float_of(row[7]),
            float_of(row[8]),  float_of(row[9]),
            float_of(row[10]), ot3::test::flag_of(row[11]) ? IntegralMoves::None : IntegralMoves::Both};
        ++number;
        CAPTURE(number);
        CHECK(bits(trim.update(input, tuning)) == bits(float_of(row[12])));
        CHECK(bits(trim.state().integral_k) == bits(float_of(row[13])));
        CHECK(bits(trim.state().gain) == bits(float_of(row[14])));
        CHECK(bits(trim.state().rate_first) == bits(float_of(row[15])));
        CHECK(bits(trim.state().rate_second) == bits(float_of(row[16])));
    }
}

TEST_CASE("trim: preset") {
    int number = 0;
    for (const auto& row : ot3::test::rows_of(stage("trim preset"), "trimAuth, gain, x, err, I after", 60)) {
        Trim trim({0.0F, float_of(row[1]), 0.0F, 0.0F});
        trim.preset(float_of(row[2]), float_of(row[3]), float_of(row[0]));
        ++number;
        CAPTURE(number);
        CHECK(bits(trim.state().integral_k) == bits(float_of(row[4])));
    }
}

TEST_CASE("fallback: update, then preset") {
    int number = 0;
    for (const auto& row : ot3::test::rows_of(
             stage("fallback"), "Kp, Ki, M, J, err, dt, result, J after update, preset flow, J after preset", 100)) {
        const FallbackTuning tuning{float_of(row[0]), float_of(row[1]), float_of(row[2])};
        FallbackPi fallback(float_of(row[3]));
        ++number;
        CAPTURE(number);
        CHECK(bits(fallback.update(float_of(row[4]), float_of(row[5]), tuning)) == bits(float_of(row[6])));
        CHECK(bits(fallback.integral_c()) == bits(float_of(row[7])));
        fallback.preset(float_of(row[8]), float_of(row[4]), tuning);
        CHECK(bits(fallback.integral_c()) == bits(float_of(row[9])));
    }
}

TEST_CASE("pulse times") {
    int number = 0;
    for (const auto& row : ot3::test::rows_of(stage("pulse times"), "minBurnSec, maxCyclesH, duty, on s, off s", 200)) {
        const PulseTimes times =
            pulse_times(row[0].integer<std::uint16_t>(), row[1].integer<std::uint8_t>(), float_of(row[2]));
        ++number;
        CAPTURE(number);
        CHECK(times.on_s == row[3].integer<std::uint32_t>());
        CHECK(times.off_s == row[4].integer<std::uint32_t>());
    }
}

TEST_CASE("condensing guard") {
    const ot3::json::Value file = ot3::test::load_vectors("04-stages-review.json");
    CondensingGuard guard;
    int number = 0;
    for (const auto& row : ot3::test::rows_of(file["data"]["condensing guard"],
                                              "now ms, demand, err, avgRet, condTarget, guard after", 390)) {
        const float limit = guard.limit(
            {row[0].integer<std::uint32_t>(), float_of(row[1]), float_of(row[2]), float_of(row[3]), float_of(row[4])});
        ++number;
        CAPTURE(number);
        CHECK(bits(limit) == bits(float_of(row[5])));
    }
}

}  // namespace
