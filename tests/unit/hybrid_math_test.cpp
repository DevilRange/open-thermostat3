#include "ot3/hybrid_math.h"

#include <doctest/doctest.h>

#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <limits>

#include "hybrid_bench.h"
#include "ot3/hybrid_inputs.h"
#include "ot3/hybrid_pow.h"
#include "ot3/hybrid_settings.h"
#include "ot3/hybrid_time_mark.h"

namespace {

using namespace ot3::hybrid;
using ot3::test::near;

TEST_CASE("hybrid: limits, also with bounds in the wrong order and without a value") {
    CHECK(limited(5.0F, 1.0F, 6.0F) == 5.0F);
    CHECK(limited(0.0F, 1.0F, 6.0F) == 1.0F);
    CHECK(limited(7.0F, 1.0F, 6.0F) == 6.0F);
    CHECK(limited(7.0F, 8.0F, 6.0F) == 8.0F);
    CHECK_FALSE(known(limited(kNoValue, 1.0F, 6.0F)));
}

TEST_CASE("hybrid: the filter starts with the first value and keeps it without a new one") {
    float value = kNoValue;
    filter(value, 100.0F, kNoValue, 1.0F);
    CHECK_FALSE(known(value));
    filter(value, 100.0F, 8.0F, 1.0F);
    CHECK(value == 8.0F);
    filter(value, 100.0F, kNoValue, 1.0F);
    CHECK(value == 8.0F);
    filter(value, 100.0F, 12.0F, 25.0F);
    CHECK(value == 9.0F);
    filter(value, 100.0F, 12.0F, 500.0F);  // never beyond the input
    CHECK(value == 12.0F);
}

TEST_CASE("hybrid: power, special values") {
    CHECK(curve_power(0.3F, 0.0F) == 1.0F);
    CHECK(curve_power(kNoValue, 0.0F) == 1.0F);
    CHECK(curve_power(0.3F, 1.0F) == 0.3F);
    CHECK(curve_power(0.0F, 0.8F) == 0.0F);
    CHECK(curve_power(1.0F, 0.8F) == 1.0F);
    CHECK_FALSE(known(curve_power(kNoValue, 0.8F)));
    CHECK(curve_power(0.25F, 0.5F) == 0.5F);
}

TEST_CASE("hybrid: power, each part of the range") {
    for (const float base : {0.05F, 0.3F, 0.55F, 0.7F, 0.9F, 1.1F, 1.2F}) {
        for (const float exponent : {0.1F, 0.72F, 0.8F, 1.3F, 1.99F}) {
            CHECK(curve_power(base, exponent) == near(std::pow(base, exponent)).epsilon(1e-6));
        }
    }
}

TEST_CASE("hybrid: power, results too small for a normal number") {
    constexpr float kSmallest = std::numeric_limits<float>::denorm_min();  // 2 to the power of -149
    CHECK(curve_power(kSmallest, 0.8F) == near(1.3e-36F).epsilon(0.02));
    CHECK(curve_power(kSmallest, 1.5F) == 0.0F);
    CHECK(curve_power(0x1p-100F, 1.4F) == 0x1p-140F);
    CHECK(curve_power(0x1p-100F, 1.5F) == 0.0F);  // exactly 2 to the power of -150
}

TEST_CASE("hybrid: a time mark, set and not set") {
    TimeMark mark;
    CHECK_FALSE(mark.is_set());
    CHECK(mark.elapsed_ms(700) == 700);
    mark.set(500);
    CHECK(mark.is_set());
    CHECK(mark.elapsed_ms(700) == 200);
    mark.clear();
    CHECK_FALSE(mark.is_set());
    mark.set(0);  // as in the original
    CHECK_FALSE(mark.is_set());
}

TEST_CASE("hybrid: an end time ahead, also across the wrap, and its return after 24.9 days") {
    TimeMark end;
    CHECK_FALSE(end.is_ahead(0xFFFFFF00U));
    end.set(100);
    CHECK(end.is_ahead(0xFFFFFF00U));
    CHECK(end.is_ahead(99));
    CHECK_FALSE(end.is_ahead(100));
    CHECK_FALSE(end.is_ahead(100 + 0x80000000U));
    CHECK(end.is_ahead(101 + 0x80000000U));  // spec 04, H8
}

TEST_CASE("hybrid: base temperature of the emitters") {
    CHECK(emitter_base(0.0F) == 27.0F);
    CHECK(emitter_base(-1.0F) == 27.0F);
    CHECK(emitter_base(0.1F) == 20.0F);
    CHECK(emitter_base(55.0F) == 20.0F);
    CHECK(emitter_base(55.1F) == 27.0F);
}

TEST_CASE("hybrid: boiler readings, plausible and not") {
    BoilerReadings readings{};
    readings.flow_c = 45.0F;
    readings.return_c = 38.0F;
    readings.return_usable = true;
    readings.modulation_percent = 100;
    readings.capacity_kw = 24;
    readings.min_modulation_percent = 15;
    readings.ch_active = true;
    const BoilerSample good = boiler_sample(readings);
    CHECK(good.flow_c == 45.0F);
    CHECK(good.return_c == 38.0F);
    CHECK(good.modulation_percent == 100.0F);
    CHECK(good.min_modulation_percent == 15.0F);
    CHECK(good.ch_active);
    CHECK_FALSE(good.flame);
    CHECK_FALSE(good.hot_water_active);
    CHECK(good.on_off_control_allowed);

    readings.flow_c = 0.5F;
    readings.return_c = 95.0F;
    readings.modulation_percent = 101;
    readings.capacity_kw = 0;
    readings.pump_control_off = true;
    readings.flame = true;
    readings.hot_water_active = true;
    const BoilerSample bad = boiler_sample(readings);
    CHECK_FALSE(known(bad.flow_c));
    CHECK_FALSE(known(bad.return_c));
    CHECK_FALSE(known(bad.modulation_percent));
    CHECK_FALSE(known(bad.min_modulation_percent));
    CHECK(bad.flame);
    CHECK(bad.hot_water_active);
    CHECK_FALSE(bad.on_off_control_allowed);

    readings.flow_c = 110.0F;
    readings.return_c = 38.0F;
    readings.return_usable = false;
    CHECK_FALSE(known(boiler_sample(readings).flow_c));
    CHECK_FALSE(known(boiler_sample(readings).return_c));
}

}  // namespace
