#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <string_view>

// What the pages show. The application fills a View in every pass; the screen knows nothing about where the values come
// from. Texts only have to live as long as the call that takes the View.
namespace ot3::screen {

inline constexpr float kUnknown = std::numeric_limits<float>::quiet_NaN();

enum class HeatingMode : std::uint8_t { Off, Heat, Cool, Manual };

struct HeatingView {
    HeatingMode mode = HeatingMode::Off;
    float room_c = kUnknown;
    float flow_c = kUnknown;
    float room_target_c = 0.0F;
    float room_target_min_c = 0.0F;
    float room_target_max_c = 0.0F;
    float room_target_step_c = 1.0F;  // above 0
    float flow_target_c = 0.0F;       // used in mode manual
    float flow_target_max_c = 0.0F;   // CH max in effect
};

struct WaterView {
    bool is_on = false;
    bool is_heating = false;  // the boiler is heating water now, as `w_action` of the web page says
    float temperature_c = kUnknown;
    float target_c = 0.0F;
    float target_min_c = 0.0F;
    float target_max_c = 0.0F;
};

// Answering: the last valid answer is recent enough for the lit icon. Lost: none for so long, or never, that it is an
// error. The times are in specs/05d-screen-design.md, sections 5 and 6.
enum class BoilerLink : std::uint8_t { Answering, Silent, Lost };

struct BoilerView {
    BoilerLink link = BoilerLink::Lost;
    bool can_cool = false;
    std::string_view activity;  // what is done for the rooms: off, idle, heating or cooling
    bool fault = false;
    bool service = false;
};

// Heating is held back by the burner protection (docs/features/F05-burner-protection.md). Its words are those of the
// core, the same everywhere.
struct PauseView {
    std::string_view phase;                      // "resting" or "waiting"; empty: no pause, or the protection is off
    std::string_view reason;                     // "last burn" or "low demand"
    std::optional<std::uint16_t> minutes_left;   // until it ends at the latest, above 0
    std::optional<std::uint16_t> last_burn_min;  // if that is the reason; whole minutes, 0: shorter than one
};

enum class SensorSource : std::uint8_t { BuiltIn, Mqtt, Bluetooth, External };

struct RoomSensorView {
    SensorSource source = SensorSource::BuiltIn;  // the chosen one, also while the built-in sensor stands in
    bool works = false;        // it or its stand-in has given a room value since it was chosen, and has not failed
    bool on_fallback = false;  // the chosen sensor has failed, and the built-in one stands in for it (F01)
};

// For the choice of the Bluetooth sensor. Addresses in small letters with ":".
struct BluetoothView {
    bool is_scanning = false;
    std::string_view stored_address;          // empty: none
    std::span<const std::string_view> found;  // also while a scan runs
};

struct NetworkView {
    std::string_view station_address;  // empty: not connected
    std::string_view setup_address;    // empty: the set-up network is off
    // Name of the network to connect to. Empty: none is stored; no value: it could not be read.
    std::optional<std::string_view> stored_name = std::string_view();
};

inline constexpr std::size_t kDaysPerWeek = 7;
enum class Weekday : std::uint8_t { Monday, Tuesday, Wednesday, Thursday, Friday, Saturday, Sunday };

// Both as they are stored: "06:00", "16.5". Empty if there is no text or no number; such a point never acts.
struct SchedulePoint {
    std::string_view time;
    std::string_view temperature;
};

struct ScheduleView {
    bool is_on = false;
    // False if the stored text is no schedule at all: then the page keeps what it showed before.
    bool is_readable = true;
    // From Monday; the points of a day sorted by time, those without a usable one last.
    std::array<std::span<const SchedulePoint>, kDaysPerWeek> days;
};

// For the choice of the network.
enum class WifiScan : std::uint8_t {
    None,  // none has ended yet, or the last one failed
    Running,
    Done,
};
// Why there is no connection, only while that is certain (docs/design-decisions.md, 61).
enum class WifiTrouble : std::uint8_t { None, NotFound, CheckPassword };
// What has become of the network that the user entered last.
enum class WifiKeeping : std::uint8_t { Stored, Storing, Failed };
struct WifiView {
    WifiScan scan = WifiScan::None;
    WifiTrouble trouble = WifiTrouble::None;  // with the network of NetworkView::stored_name
    WifiKeeping keeping = WifiKeeping::Stored;
    // Names, the best one first; used once the scan is done. None may be empty: leave hidden networks out.
    std::span<const std::string_view> found;
    // One for each name: it cannot be joined without a password. Stays with the names while the next scan runs.
    std::span<const bool> needs_password;
};

// Of the chosen Bluetooth sensor.
struct BluetoothSensorView {
    std::int16_t signal_dbm = 0;
    std::uint16_t battery_mv = 0;
    std::uint8_t battery_percent = 0;
    std::uint8_t packet_loss_percent = 0;
};

enum class NextPointState : std::uint8_t {
    Unknown,   // no point will act; the original also: not looked up yet
    None,      // the schedule has no point that can be used
    Unusable,  // its time makes no sense
    Known,
};
struct NextPointView {
    NextPointState state = NextPointState::Unknown;
    float temperature_c = kUnknown;
    Weekday day = Weekday::Monday;
    std::string_view time;  // "06:30"
};

struct SystemView {
    std::string_view firmware_version;
    std::uint32_t uptime_s = 0;
    std::string_view local_time;  // "2026-01-14 18:24:00"; empty: unknown
    bool may_sleep = true;
    BluetoothSensorView bluetooth_sensor;
    NextPointView next_point;
    std::string_view trouble;          // the first one that applies, in words (05d, 6); empty: none
    bool settings_are_closed = false;  // they could not be opened, so every reset erases all of them and Wi-Fi (B144)
};

struct DisplayView {
    std::uint8_t brightness = 0;
    std::uint8_t dimmed_brightness = 0;
    std::uint8_t dim_after_s = 0;  // 0: never
    std::uint8_t off_after_s = 0;  // 0: never
};

struct View {
    HeatingView heating;
    WaterView water;
    BoilerView boiler;
    PauseView pause;
    RoomSensorView room_sensor;
    BluetoothView bluetooth;
    NetworkView network;
    ScheduleView schedule;
    WifiView wifi;
    DisplayView display;
    SystemView system;
};

}  // namespace ot3::screen
