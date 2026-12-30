#include "ot3/settings_refusal.h"

#include <algorithm>
#include <array>
#include <cstddef>

namespace ot3::settings {

namespace {

struct Answer {
    Refusal refusal{};
    std::string_view text;
};

constexpr std::array kAnswers = {
    Answer{Refusal::None, "OK"},
    Answer{Refusal::BrokenJson, "The body is not complete JSON"},
    Answer{Refusal::ModulationMissing, "Payload should contain a 'maxRelModLevel' property of type uint8_t"},
    Answer{Refusal::ModulationRange, "A 'maxLevel' property should be in [0..100] range"},
    Answer{Refusal::LoopFlagMissing, "Payload should contain a 'loopMaxRelModLevel' property of type bool"},
    Answer{Refusal::MemberIdMissing, "Payload should contain a 'memberId' property of type uint8_t"},
    Answer{Refusal::RoomLimits, "'roomSpMin' must be below 'roomSpMax'; nothing was changed"},
    Answer{Refusal::ScheduleTooLong, "The schedule is too long (3999 characters at most); the old one stays"},
    Answer{Refusal::NoSchedule, "The schedule is not a JSON object; the old one stays"},
    Answer{Refusal::PasswordTooLong, "The password is too long (241 bytes at most)"},
    Answer{Refusal::NoSensorAddress, "No Bluetooth sensor was chosen; nothing was changed"},
    Answer{
        Refusal::SensorAddress,
        "selectedDevice is not a Bluetooth address like a4:c1:38:01:02:03; nothing was changed",
    },
    Answer{Refusal::SensorMode, "mode should be BuiltIn, MQTT, Bluetooth or External"},
    Answer{Refusal::NoHold, "hold not available (cool mode or unusable setpoint)"},
    Answer{Refusal::HoldMode, "invalid mode"},
    Answer{Refusal::HoldTemperature, "temp is not a valid number; nothing was changed"},
    Answer{Refusal::HoldMinutes, "minutes is not a valid number; nothing was changed"},
    Answer{Refusal::HoldMinutesBelowZero, "minutes should be 0 or more; nothing was changed"},
    Answer{Refusal::NoRoom, "no room for this text"},
};
static_assert(kAnswers.size() == static_cast<std::size_t>(Refusal::NoRoom) + 1, "a refusal has no text");

}  // namespace

std::string_view text_of(Refusal refusal) {
    return std::ranges::find(kAnswers, refusal, &Answer::refusal)->text;  // every refusal is in the table
}

}  // namespace ot3::settings
