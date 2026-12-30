#pragma once

#include <map>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "original_behaviour.h"
#include "ot3/ot_link.h"
#include "ot_control_standin.h"
#include "vectors.h"

namespace ot3::test {

/// All faults of the original: the vectors record what it does.
inline constexpr Deviations kOriginal = as_the_original();

/// The link with everything around it that the vectors name.
struct Fixture {
    explicit Fixture(std::uint32_t start_ms = 1000, const Deviations& deviations = kOriginal)
        : now_ms(start_ms), link(link::make_link(start_ms, deviations)) {}

    std::uint32_t now_ms;
    link::OpenThermLink link;
    ControlStandIn control;

    /// One pass of the OpenTherm task. A NaN as room temperature means unknown.
    link::PassResult pass(float own_setpoint_c, float room_c);
};

/// Puts the states of a "state" or "set" entry in place, by their names in spec 02, section 3.
void set_states(Fixture& fixture, const json::Value& states);

/// Numbers, or the letters of the capability map.
using StateValue = std::variant<double, std::string>;
using States = std::map<std::string, StateValue, std::less<>>;

/// Every state that the vectors list under "changes", by its name there.
[[nodiscard]] States snapshot(const Fixture& fixture);

/// Compares what changed between two snapshots with a "changes" entry. Returns a text for every difference.
[[nodiscard]] std::vector<std::string> compare_changes(const States& before, const States& after,
                                                       const json::Value& expected);

/// The capability map as in the vectors, for example "SPPUQ...".
[[nodiscard]] std::string capability_letters(const link::CapabilityMap& map);
void set_capability_letters(link::CapabilityMap& map, std::string_view letters);

}  // namespace ot3::test
