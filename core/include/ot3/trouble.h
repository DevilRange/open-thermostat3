#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

/// The one trouble that the status line of the screen and `c_error` and `uiError` of the web page tell (spec 05d, 6 and
/// spec 03c, 4.7).
namespace ot3 {

/// In the order of their rank, the first one counts. Those marked "ours" are not in the original.
enum class Trouble : std::uint8_t {
    BoilerLost,
    BoilerFault,
    BoilerService,
    RoomSensor,
    WithoutNetwork,       ///< ours (docs/design-decisions.md, 68, second step)
    ReducedAfterCrashes,  ///< ours (the same, first step)
    BuiltInStandsIn,      ///< ours (F01)
    Storage,              ///< ours (B144, B165)
    Mqtt,
    None,
};

struct TroubleSigns {
    bool boiler_lost;     ///< link::BoilerPresence::is_lost()
    bool boiler_fault;    ///< link::BoilerModel::fault
    bool boiler_service;  ///< link::BoilerModel::diagnostic
    bool room_is_known;   ///< there is a good room temperature, also from the sensor that stands in for the chosen one
    bool mqtt_in_use;     ///< set up and started
    bool mqtt_connected;
};

/// What only the screen tells in this line; the web page has notices of its own for it.
struct OwnTroubleSigns {
    bool without_network;        ///< not even Wi-Fi and page after crash upon crash
    bool reduced_after_crashes;  ///< without Bluetooth, MQTT and weather
    bool builtin_stands_in;
    bool storage_failed;  ///< the settings could not be opened, or something in use could not be stored
};
inline constexpr OwnTroubleSigns kNoOwnTrouble = {
    .without_network = false,
    .reduced_after_crashes = false,
    .builtin_stands_in = false,
    .storage_failed = false,
};

[[nodiscard]] Trouble first_trouble(const TroubleSigns& signs, const OwnTroubleSigns& ours);

/// What is told behind the name of a fault of the boiler and of a trouble with MQTT.
struct TroubleDetails {
    std::uint8_t fault_code = 0;
    std::string_view faults;      ///< BoilerFaults::text()
    std::string_view mqtt_error;  ///< empty: no reason is known
};

/// The line in words, the same for screen and page; empty without trouble.
class TroubleLine {
public:
    TroubleLine() = default;
    TroubleLine(Trouble trouble, const TroubleDetails& details);
    [[nodiscard]] std::string_view text() const { return {text_.data(), size_}; }

private:
    /// Room for the longest fault of the boiler; no reason of MQTT is longer. What does not fit is cut off.
    static constexpr std::size_t kLongest = 128;

    void append(std::string_view part);
    void append_fault(const TroubleDetails& details);

    std::array<char, kLongest> text_{};
    std::size_t size_ = 0;
};

}  // namespace ot3
