#pragma once

#include <cstdint>
#include <limits>
#include <optional>

#include "ot3/burner_report.h"
#include "ot3/hold.h"
#include "ot3/ot_boiler.h"
#include "ot3/outside_temperature.h"
#include "ot3/required.h"
#include "ot3/room_temperature.h"

namespace ot3::mqtt {

inline constexpr float kNoTemperature = std::numeric_limits<float>::quiet_NaN();

/// A sensor or service that can be chosen as a source.
struct SourceReport {
    Required<bool> selected;   ///< the settings pass has it in use, for the room or for the outside
    Required<bool> connected;  ///< it has a current value, whether selected or not
    float temperature_c = kNoTemperature;
    std::optional<std::uint32_t> last_seen_s;
};

/// A source that is not chosen and has no value.
inline constexpr SourceReport kNoSource{
    .selected = false,
    .connected = false,
    .temperature_c = kNoTemperature,
    .last_seen_s = {},
};

/// The Bluetooth sensor. A value that this kind of sensor does not send is left out.
struct BluetoothReport {
    Required<bool> connected;  ///< it has a current value
    std::optional<std::uint16_t> battery_mv;
    std::optional<std::uint8_t> battery_percent;
    std::optional<std::uint8_t> humidity_percent;
    float temperature_c = kNoTemperature;
    std::optional<std::uint8_t> packet_loss_percent;  ///< whole, the fraction is cut
    std::optional<std::int8_t> rssi_dbm;
    std::optional<std::uint32_t> last_seen_s;
};

/// Nothing is known from the sensor.
inline constexpr BluetoothReport kNoBluetooth{
    .connected = false,
    .battery_mv = {},
    .battery_percent = {},
    .humidity_percent = {},
    .temperature_c = kNoTemperature,
    .packet_loss_percent = {},
    .rssi_dbm = {},
    .last_seen_s = {},
};

struct DisplayReport {
    std::uint8_t level;  ///< brightness now
    bool lit;
    bool dimmed;
    std::uint16_t ambient_light;
};

/// The hold that runs now, see schedule::Hold.
struct HoldReport {
    schedule::HoldMode mode;
    float temperature_c;
    std::int64_t until_s;  ///< end as Unix time; 0 = no end, or not known yet

    friend bool operator==(const HoldReport&, const HoldReport&) = default;
};

/// The times of burner protection (F05) that are still to come, as Unix time; nothing without a clock. See BurnerClock.
struct BurnerTimes {
    std::optional<std::int64_t> until_s;        ///< end of a pause at the latest
    std::optional<std::int64_t> rest_until_s;   ///< end of the rest; more waiting may follow
    std::optional<std::int64_t> aside_until_s;  ///< end of the day aside, only with AsideCase::RoomCoolsTooFast

    friend bool operator==(const BurnerTimes&, const BurnerTimes&) = default;
};

/// Everything besides the settings that goes to the broker: one consistent copy of the values of control, OpenTherm
/// and sensors.
struct LiveValues {
    control::RoomState room;           ///< `raw_c`: the value of the chosen sensor
    float room_filtered_c = 0.0F;      ///< the slow one that the control works with
    float outside_c = kNoTemperature;  ///< of the selected source
    float flow_setpoint_c = 0.0F;      ///< the one that is sent to the boiler

    link::BoilerModel boiler;
    bool boiler_lost = false;        ///< no answer for 60 s
    bool cooling_requested = false;  ///< the bit for cooling in the last status word that we sent
    std::optional<float> integral;   ///< nothing while the retained value is awaited
    bool integral_restored = false;  ///< the waiting is over

    std::optional<float> wired_c;  ///< the sensors themselves, whether selected or not; nothing if there is none
    std::optional<float> builtin_c;
    std::optional<BluetoothReport> bluetooth;  ///< nothing if it is not selected
    SourceReport pushed_room = kNoSource;
    SourceReport builtin = kNoSource;
    SourceReport wired = kNoSource;
    SourceReport pushed_outside = kNoSource;
    SourceReport diyless = kNoSource;
    SourceReport open_weather_map = kNoSource;
    SourceReport weather_api = kNoSource;

    HoldReport hold{};
    /// Where the outside temperature comes from that the heating curve works with: control::Orders::curve_outside
    control::CurveOutside::Origin curve_outside = control::CurveOutside::Origin::None;
    bool room_fallback = false;  ///< the built-in sensor stands in for the chosen one: control::Orders::room_fallback

    control::BurnerReport burner;  ///< F05; a copy, for the messages are not written in the main loop
    BurnerTimes burner_times;
    /// It is stored that the broker may have the announcements of F05, perhaps from before the last start. They go out
    /// only when this is true, and it stays true until Session::burner_is_withdrawn: so no power cut can leave sensors
    /// behind that nobody removes.
    bool burner_was_announced = false;

    DisplayReport display{};
    std::uint32_t uptime_s = 0;
    std::optional<std::int32_t> wifi_rssi_dbm;  ///< nothing without Wi-Fi
};

}  // namespace ot3::mqtt
