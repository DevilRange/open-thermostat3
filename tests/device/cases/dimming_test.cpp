#include "ot3/display/dimming.h"

#include <doctest/doctest.h>

#include <initializer_list>

using ot3::display::Dimming;
using ot3::display::Light;
using ot3::display::LightSettings;

namespace {

/// The values of a new unit (specs/03).
constexpr LightSettings kNewUnit{
    .active_brightness = 255, .dimmed_brightness = 150, .dim_after_s = 30, .off_after_s = 60};

/// The display after `idle_ms` without a touch, with one pass every 50 ms.
Light after(std::uint32_t idle_ms, const LightSettings& settings, std::uint32_t start_ms = 1000) {
    Dimming dimming;
    dimming.touched(start_ms);
    Light light = Light::Bright;
    for (std::uint32_t passed_ms = 0; passed_ms <= idle_ms; passed_ms += 50) {
        light = dimming.update(start_ms + passed_ms, settings);
    }
    return light;
}

}  // namespace

TEST_CASE("dims after 30 s and goes off after 60 s") {
    CHECK(after(29'950, kNewUnit) == Light::Bright);
    CHECK(after(30'000, kNewUnit) == Light::Dimmed);
    CHECK(after(59'950, kNewUnit) == Light::Dimmed);
    CHECK(after(60'000, kNewUnit) == Light::Off);
}

TEST_CASE("0 means never, and off comes before dim if its time is shorter") {
    CHECK(after(300'000, {.dim_after_s = 0, .off_after_s = 0}) == Light::Bright);
    CHECK(after(300'000, {.dim_after_s = 30, .off_after_s = 0}) == Light::Dimmed);
    CHECK(after(59'950, {.dim_after_s = 0, .off_after_s = 60}) == Light::Bright);
    CHECK(after(20'000, {.dim_after_s = 30, .off_after_s = 20}) == Light::Off);
}

TEST_CASE("a touch makes it bright again") {
    Dimming dimming;
    dimming.touched(0);
    CHECK(dimming.update(70'000, kNewUnit) == Light::Off);
    dimming.touched(70'010);
    CHECK(dimming.update(70'020, kNewUnit) == Light::Bright);
    CHECK(dimming.update(100'010, kNewUnit) == Light::Dimmed);
}

TEST_CASE("the start of the clock at 0 again changes nothing") {
    CHECK(after(29'950, kNewUnit, 0xFFFFFFFFU - 5000U) == Light::Bright);
    CHECK(after(30'000, kNewUnit, 0xFFFFFFFFU - 5000U) == Light::Dimmed);
    // Off for so long that the time without a touch does not fit into 32 bits
    Dimming dimming;
    dimming.touched(0);
    std::uint32_t now_ms = 0;
    for (int half = 0; half < 5; ++half) {
        now_ms += 0x80000000U;
        CHECK(dimming.update(now_ms, kNewUnit) == Light::Off);
    }
}

TEST_CASE("off on demand also with off time 0, until the next touch (B59)") {
    for (const std::uint8_t off_after_s : {std::uint8_t{0}, std::uint8_t{60}}) {
        const LightSettings settings{
            .active_brightness = 255, .dimmed_brightness = 150, .dim_after_s = 30, .off_after_s = off_after_s};
        Dimming dimming;
        dimming.touched(1'000);
        dimming.ask_for(Light::Off, settings);
        CHECK(dimming.update(1'050, settings) == Light::Off);
        CHECK(dimming.update(500'000, settings) == Light::Off);
        dimming.touched(500'010);
        CHECK(dimming.update(500'020, settings) == Light::Bright);
    }
}

TEST_CASE("dimmed on demand: at once, off after the rest of its time, also when it is dimmed already") {
    Dimming dimming;
    dimming.touched(0);
    dimming.ask_for(Light::Dimmed, kNewUnit);
    CHECK(dimming.update(10, kNewUnit) == Light::Dimmed);
    CHECK(dimming.update(20'000, kNewUnit) == Light::Dimmed);
    dimming.ask_for(Light::Dimmed, kNewUnit);
    CHECK(dimming.update(49'999, kNewUnit) == Light::Dimmed);
    CHECK(dimming.update(50'000, kNewUnit) == Light::Off);
}

TEST_CASE("dimmed on demand wakes a dark screen, whatever made it dark (specs/05c, section 5)") {
    Dimming dimming;
    dimming.touched(0);
    CHECK(dimming.update(70'000, kNewUnit) == Light::Off);
    dimming.ask_for(Light::Dimmed, kNewUnit);
    CHECK(dimming.update(70'050, kNewUnit) == Light::Dimmed);
    CHECK(dimming.update(100'000, kNewUnit) == Light::Off);
    dimming.touched(110'000);
    dimming.ask_for(Light::Off, kNewUnit);
    CHECK(dimming.update(110'050, kNewUnit) == Light::Off);
    dimming.ask_for(Light::Dimmed, kNewUnit);
    CHECK(dimming.update(110'100, kNewUnit) == Light::Dimmed);
}

TEST_CASE("dimmed on demand does nothing if it is never to dim, and does not last if off comes first") {
    const LightSettings never{.active_brightness = 255, .dimmed_brightness = 150, .dim_after_s = 0, .off_after_s = 0};
    Dimming dimming;
    dimming.touched(0);
    dimming.ask_for(Light::Dimmed, never);
    CHECK(dimming.update(10, never) == Light::Bright);
    dimming.ask_for(Light::Off, never);
    dimming.ask_for(Light::Dimmed, never);
    CHECK(dimming.update(20, never) == Light::Off);
    const LightSettings off_first{
        .active_brightness = 255, .dimmed_brightness = 150, .dim_after_s = 30, .off_after_s = 20};
    dimming.touched(100);
    dimming.ask_for(Light::Dimmed, off_first);
    CHECK(dimming.update(110, off_first) == Light::Off);
}
