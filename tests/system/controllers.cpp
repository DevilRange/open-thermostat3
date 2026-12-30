#include "controllers.h"

#include <algorithm>
#include <vector>

#include "core_adapter.h"
#include "fix_notes.h"
#include "stand_in.h"

namespace ot3::sim {

namespace {

std::string full_name(Mistake mistake) {
    return mistake == Mistake::None ? "stand-in" : "stand-in: " + std::string{name_of(mistake)};
}

/// "original+B10+B06" has only these fixes, "core-B10" all but these. By name or B number, exactly as they are named:
/// what a fix needs beside it is not added. Empty if a name is unknown.
std::optional<Fixes> fixes_by_name(std::string_view name) {
    const char sign = name.starts_with("core-") ? '-' : '+';
    if (sign == '+' && !name.starts_with("original+")) {
        return std::nullopt;
    }
    Fixes fixes = sign == '-' ? Fixes{} : kNoFixes;
    name.remove_prefix(name.find(sign) + 1);
    while (true) {
        const std::size_t end = name.find(sign);
        const std::string_view one = name.substr(0, end);
        bool found = false;
        for (const Switch& candidate : switches()) {
            if (candidate.name == one || candidate.bug == one) {
                candidate.set(fixes, sign == '+');
                found = true;
            }
        }
        if (!found) {
            return std::nullopt;
        }
        if (end == std::string_view::npos) {
            return fixes;
        }
        name.remove_prefix(end + 1);
    }
}

}  // namespace

MakeThermostat stand_in(const StandInOptions& options) {
    return [options] { return std::make_unique<StandIn>(options); };
}

std::optional<MakeThermostat> controller_by_name(std::string_view name) {
    if (name == "core") {
        return [] { return std::make_unique<CoreThermostat>(Fixes{}); };
    }
    if (name == "original") {
        return [] { return std::make_unique<CoreThermostat>(kNoFixes); };
    }
    if (const std::optional<Fixes> fixes = fixes_by_name(name)) {
        return [fixes = *fixes] { return std::make_unique<CoreThermostat>(fixes); };
    }
    for (std::uint8_t i = 0; i < static_cast<std::uint8_t>(Mistake::Count); ++i) {
        const auto mistake = static_cast<Mistake>(i);
        if (name == full_name(mistake)) {
            return stand_in({.mistake = mistake});
        }
    }
    return std::nullopt;
}

std::string controller_names() {
    std::string names = "core\noriginal\n";
    names += "core-FIX[-FIX...]        all fixes but these, by name or B number\n";
    names += "original+FIX[+FIX...]    only these fixes\n";
    for (std::uint8_t i = 0; i < static_cast<std::uint8_t>(Mistake::Count); ++i) {
        names += full_name(static_cast<Mistake>(i)) + "\n";
    }
    return names;
}

}  // namespace ot3::sim
