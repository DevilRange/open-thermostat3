#pragma once

#include <array>
#include <bit>
#include <cstddef>
#include <span>

#include "ot3/schedule_deviations.h"
#include "ot3/settings_deviations.h"
#include "ot3/settings_table.h"

/// Settings, schedule and hold as the original has them.
namespace ot3::test {

/// Every correction off, also those that are added later: the structs consist of nothing but bools.
template <typename Deviations>
constexpr Deviations all_off() {
    return std::bit_cast<Deviations>(std::array<bool, sizeof(Deviations)>{});
}

/// Only this correction on, for example `only_one(&ScheduleDeviations::point_applied_once)`.
template <typename Deviations>
constexpr Deviations only_one(bool Deviations::* deviation) {
    auto deviations = all_off<Deviations>();
    deviations.*deviation = true;
    return deviations;
}

/// All corrections but this one.
template <typename Deviations>
constexpr Deviations all_but(bool Deviations::* deviation) {
    Deviations deviations;
    deviations.*deviation = false;
    return deviations;
}

inline constexpr auto kAsTheOriginal = all_off<settings::SettingsDeviations>();
inline constexpr auto kScheduleAsTheOriginal = all_off<schedule::ScheduleDeviations>();

/// The settings that the original has. Ours stand behind them.
inline constexpr std::size_t kCountOfTheOriginal = 100;
inline constexpr auto kTableOfTheOriginal = std::span(settings::kTable).first<kCountOfTheOriginal>();

}  // namespace ot3::test
