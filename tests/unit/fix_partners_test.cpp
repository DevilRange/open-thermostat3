// Fixes that are worse than the original without a partner: allowed() refuses the half, not the whole.
#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <string_view>

#include "../support/hybrid_fixes.h"
#include "../support/original_behaviour.h"
#include "ot3/deviations.h"
#include "ot3/hybrid_deviations.h"

namespace {

using ot3::Deviations;
using ot3::hybrid::HybridDeviations;
using ot3::test::as_the_original;
using ot3::test::kHybridOriginal;

template <typename Switches>
struct Pair {
    std::string_view name;
    bool Switches::* fix;
    bool Switches::* partner;
};

constexpr std::array<Pair<Deviations>, 12> kPairs{{
    {"B13 without B02", &Deviations::works_without_room_value, &Deviations::off_ignores_sensor_failure},
    {"B13 without B47", &Deviations::works_without_room_value, &Deviations::pushed_lasts_longer},
    {"B03 without B13", &Deviations::builtin_needs_reading, &Deviations::works_without_room_value},
    {"B63 without B13", &Deviations::power_on_value_dropped, &Deviations::works_without_room_value},
    {"H12, range without B13", &Deviations::pushed_range_checked, &Deviations::works_without_room_value},
    {"B04 without B02", &Deviations::silent_sensor_fails, &Deviations::off_ignores_sensor_failure},
    {"B04 without B05", &Deviations::silent_sensor_fails, &Deviations::builtin_poll_by_elapsed_time},
    {"H12, filter without range", &Deviations::filter_recovers, &Deviations::pushed_range_checked},
    {"H12, band without filter", &Deviations::band_off_without_number, &Deviations::filter_recovers},
    {"B06 without the bridge", &Deviations::outside_expires, &Deviations::outside_loss_bridged},
    {"no. 65 without the bridge", &Deviations::boiler_instead_of_vendor_weather, &Deviations::outside_loss_bridged},
    {"B11 without B80", &Deviations::boiler_zero_is_a_value, &Deviations::invalid_data_is_no_value},
}};

constexpr std::array<Pair<HybridDeviations>, 5> kHybridPairs{{
    {"B70 without B77c", &HybridDeviations::hot_water_is_no_short_burn, &HybridDeviations::burn_hold_needs_flame},
    {"B72 without B139", &HybridDeviations::trim_waits_without_request, &HybridDeviations::reach_assist_is_temporary},
    {"B73 without B139", &HybridDeviations::rise_keeps_trim, &HybridDeviations::reach_assist_is_temporary},
    {"B139 without B72", &HybridDeviations::reach_assist_is_temporary, &HybridDeviations::trim_waits_without_request},
    {"B139 without B73", &HybridDeviations::reach_assist_is_temporary, &HybridDeviations::rise_keeps_trim},
}};

/// The fix, what it needs, and what that needs.
template <typename Switches, std::size_t Count>
Switches with_partners(const std::array<Pair<Switches>, Count>& pairs, bool Switches::* fix, Switches on) {
    on.*fix = true;
    for (std::size_t round = 0; round < Count; ++round) {
        for (const Pair<Switches>& pair : pairs) {
            on.*pair.partner = on.*pair.partner || on.*pair.fix;
        }
    }
    return on;
}

template <typename Switches, std::size_t Count>
void check_each(const std::array<Pair<Switches>, Count>& pairs, const Switches& original) {
    for (const Pair<Switches>& pair : pairs) {
        CAPTURE(pair.name);
        Switches on = with_partners(pairs, pair.fix, original);
        CHECK(allowed(on));
        on.*pair.partner = false;
        CHECK_FALSE(allowed(on));
        Switches all_but_partner;
        all_but_partner.*pair.partner = false;
        CHECK_FALSE(allowed(all_but_partner));
    }
}

/// Alone, a fix is refused if it is in the list, and only then. So no fix is missing in the lists above.
template <typename Switches, std::size_t Count>
void check_alone(const std::array<Pair<Switches>, Count>& pairs) {
    for (std::size_t i = 0; i < sizeof(Switches); ++i) {
        CAPTURE(i);
        std::array<bool, sizeof(Switches)> flags{};
        flags.at(i) = true;
        const auto alone = std::bit_cast<Switches>(flags);
        const bool needs_one = std::ranges::any_of(pairs, [&alone](const auto& pair) { return alone.*pair.fix; });
        CHECK(allowed(alone) != needs_one);
    }
}

TEST_CASE("a fix without its partner is refused, with it allowed") {
    check_each(kPairs, as_the_original());
    check_each(kHybridPairs, kHybridOriginal);
}

TEST_CASE("every other fix is allowed alone") {
    check_alone(kPairs);
    check_alone(kHybridPairs);
}

static_assert(allowed(as_the_original()));
static_assert(allowed(kHybridOriginal));

}  // namespace
