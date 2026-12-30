#include "ot3/trouble.h"

#include <algorithm>
#include <charconv>
#include <span>

namespace ot3 {

namespace {

std::string_view name_of(Trouble trouble) {
    switch (trouble) {
        case Trouble::BoilerLost:
            return "OT conn loss";
        case Trouble::BoilerFault:
            return "Boiler error";
        case Trouble::BoilerService:
            return "Boiler service";
        case Trouble::RoomSensor:
            return "Sensor error";
        case Trouble::WithoutNetwork:
            return "No Wi-Fi after crashes";
        case Trouble::ReducedAfterCrashes:
            return "Reduced after crashes";
        case Trouble::BuiltInStandsIn:
            return "Built-in sensor in use";
        case Trouble::Storage:
            return "Storage error";
        case Trouble::Mqtt:
            return "MQTT error";
        case Trouble::None:
            break;
    }
    return "";
}

}  // namespace

Trouble first_trouble(const TroubleSigns& signs, const OwnTroubleSigns& ours) {
    struct Line {
        Trouble trouble;
        bool applies;
    };
    const std::array lines = {
        Line{Trouble::BoilerLost, signs.boiler_lost},
        Line{Trouble::BoilerFault, signs.boiler_fault},
        Line{Trouble::BoilerService, signs.boiler_service},
        Line{Trouble::RoomSensor, !signs.room_is_known},
        Line{Trouble::WithoutNetwork, ours.without_network},
        Line{Trouble::ReducedAfterCrashes, ours.reduced_after_crashes},
        Line{Trouble::BuiltInStandsIn, ours.builtin_stands_in},
        Line{Trouble::Storage, ours.storage_failed},
        Line{Trouble::Mqtt, signs.mqtt_in_use && !signs.mqtt_connected},
    };
    const auto* const first = std::ranges::find(lines, true, &Line::applies);
    return first == lines.end() ? Trouble::None : first->trouble;
}

TroubleLine::TroubleLine(Trouble trouble, const TroubleDetails& details) {
    append(name_of(trouble));
    if (trouble == Trouble::BoilerFault) {
        append_fault(details);
    }
    if (trouble == Trouble::Mqtt) {
        append(": ");
        append(details.mqtt_error.empty() ? "Disconnected" : details.mqtt_error);
    }
}

void TroubleLine::append_fault(const TroubleDetails& details) {
    constexpr std::size_t kMostDigits = 3;
    std::array<char, kMostDigits> digits{};
    const char* const end = std::to_chars(digits.begin(), digits.end(), details.fault_code).ptr;
    append(" ");
    append({digits.data(), end});
    if (!details.faults.empty()) {
        append(" (");
        append(details.faults);
        append(")");
    }
}

[[gnu::noinline]] void TroubleLine::append(std::string_view part) {
    const std::span<char> target(text_);
    for (const char character : part) {
        if (size_ < target.size()) {
            target[size_] = character;
            ++size_;
        }
    }
}

}  // namespace ot3
