#pragma once
#include <array>
#include <string_view>

// Every text of the screen (specs/05d-screen-design.md, sections 5 to 16) that does not come with the View.
namespace ot3::screen::texts {

inline constexpr std::string_view kDegreesCelsius = "\u00b0C";
inline constexpr std::string_view kNoValue = "--";
inline constexpr const char* kMinus = "-";
inline constexpr const char* kPlus = "+";
// Temperatures before the first value is shown (05d, defect S2).
inline constexpr const char* kNumberAtStart = "00.0\u00b0C";

inline constexpr std::string_view kSetupNetwork = " setup";
inline constexpr std::string_view kConnecting = "WiFi: connecting...";

// Burner protection, not in the original (F05). Phase and reason come with the view.
inline constexpr std::string_view kNothingDone = "idle";  // the core's word
inline constexpr std::string_view kAtMost = ", at most ";
inline constexpr std::string_view kMinutes = " min";
inline constexpr std::string_view kBurnerProtection = "burner protection";
inline constexpr std::string_view kBefore = ": ";
inline constexpr std::string_view kUnderOneMinute = " < 1 min";

inline constexpr std::string_view kWaterHeating = "Heating";
inline constexpr std::string_view kWaterIdle = "Idle";
inline constexpr std::string_view kWaterOff = "Off";

inline constexpr const char* kHeatingTile = "Central Heating";
inline constexpr const char* kWaterTile = "Hot Water";
inline constexpr const char* kSensorTile = "Sensor";
inline constexpr const char* kScheduleTile = "Schedule";
inline constexpr const char* kWifiTile = "WiFi";
inline constexpr const char* kDisplayTile = "Display Settings";
inline constexpr const char* kInfoTile = "System Info";
inline constexpr const char* kResetTile = "Reset Settings";

inline constexpr const char* kSensorTitle = "Sensor Settings";
inline constexpr const char* kBuiltIn = "Built-In";
inline constexpr const char* kExternal = "External";
inline constexpr const char* kMqtt = "MQTT";
inline constexpr const char* kBluetooth = "Bluetooth";

inline constexpr const char* kScheduleTitle = "Schedule";
inline constexpr std::array<const char*, 7> kDays = {"Mo", "Tu", "We", "Th", "Fr", "Sa", "Su"};
inline constexpr std::string_view kSpacedDegrees = " \u00b0C";
inline constexpr std::string_view kNoDegrees = "--";
// What the original shows for a point without a time or a value
inline constexpr std::string_view kNoTimeOfTheOriginal = "Text";
inline constexpr std::string_view kNoDegreesOfTheOriginal = "null";
inline constexpr std::string_view kExampleTime = "23:44";
inline constexpr std::string_view kExampleC = "23.5";
inline constexpr const char* kFormTitle = "Add set point";
inline constexpr const char* kScheduleFull =
    "Schedule full, nothing added";  // in place of the title; not in the original
inline constexpr const char* kColon = ":";
inline constexpr const char* kAdd = "Add";
inline constexpr const char* kCancel = "Cancel";

inline constexpr const char* kDisplayTitle = "Display Settings";
inline constexpr const char* kBrightness = "Brightness (0..255)";
inline constexpr const char* kDimmedBrightness = "Dim brightness (0..255)";
inline constexpr const char* kDimTime = "Dim time, sec (1..255; 0 - dim off)";
inline constexpr const char* kOffTime = "Off time, sec (1..255; 0 - always on)";

inline constexpr const char* kWifiTitle = "WiFi Settings";
inline constexpr const char* kPassword = "Password";
inline constexpr std::string_view kNetworkNotFound = "Network not found: ";
inline constexpr std::string_view kCheckPassword = "Check the password: ";
inline constexpr std::string_view kNotSaved = "Not saved, please try again";
inline constexpr std::string_view kNameMissing = "No network chosen, nothing changed";
inline constexpr std::string_view kPasswordMissing = "Password missing, nothing changed";
inline constexpr std::string_view kChooseSensor = "Choose a sensor";
inline constexpr const char* kNoNamesYet = "SSID";  // in the list of networks until the first are found

inline constexpr const char* kInfoTitle = "System Info";
inline constexpr const char* kSleepMode = "Sleep mode";
inline constexpr std::string_view kFirmwareVersion = "Firmware version: ";
inline constexpr std::string_view kUpTime = "\nUp time, s: ";
inline constexpr std::string_view kSignal = "\nBLE RSSI, dBm: ";
inline constexpr std::string_view kBattery = "\nBLE battery: ";
inline constexpr std::string_view kMillivolts = "mV; ";
inline constexpr std::string_view kPercent = "%";
inline constexpr std::string_view kPacketLoss = "\nBLE packet loss: ";
inline constexpr std::string_view kTime = "\nTime: ";
inline constexpr std::string_view kUnknownTime = "--:--";
inline constexpr std::string_view kScheduleEnabled = "\nSchedule: Enabled";
inline constexpr std::string_view kScheduleDisabled = "\nSchedule: Disabled";
inline constexpr std::string_view kNextPoint = "\nSetpoint: ";
inline constexpr std::string_view kPointUnknown = "Undefined";
inline constexpr std::string_view kNoPoint = "Not Set";
inline constexpr std::string_view kPointUnusable = "Invalid";
inline constexpr std::string_view kDegreesOn = "\u00b0 on ";
inline constexpr std::array<std::string_view, 7> kDayNames = {"Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"};
inline constexpr std::string_view kComma = ", ";

// The buttons of the reset page; the first three, which erase, are also their messages.
inline constexpr const char* kResetTitle = "Reset Settings";
inline constexpr const char* kResetEverything = "WiFi and config reset";
inline constexpr const char* kResetWifi = "WiFi reset";
inline constexpr const char* kResetSettings = "Config reset";
inline constexpr const char* kRestart = "Restart";
inline constexpr const char* kRestartOfTheOriginal = "Reset";
// The questions of the buttons that erase; not in the original
inline constexpr const char* kTapAgain = "Tap again to erase";
inline constexpr const char* kTapAgainForAll = "Tap again to erase WiFi and all settings";
inline constexpr const char* kWifiStored = "WiFi settings updated.";
inline constexpr std::string_view kRestarting = "Restarting...";

inline constexpr std::string_view kNoNetwork = "NOT CONFIGURED";
inline constexpr std::string_view kNetworkUnreadable = "CFG GET ERROR";
inline constexpr std::string_view kNetworkDisconnected = "\ndisconnected";

}  // namespace ot3::screen::texts
