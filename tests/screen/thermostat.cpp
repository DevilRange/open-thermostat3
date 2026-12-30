#include "thermostat.h"

#include <algorithm>
#include <array>
#include <stdexcept>
#include <string_view>
#include <utility>

#include "ot3/boiler_faults.h"
#include "ot3/heating_action.h"

namespace ot3::screen_test {
namespace {

using screen::BoilerLink;
using screen::HeatingMode;
using screen::SensorSource;

// Defaults of specs/03a-settings.md for keys that the data does not name.
constexpr std::string_view kDefaultSettings =
    R"({"manualSetpoint": 50, "RoomSpStep": 0.5, "RoomSpMin": 5, "RoomSpMax": 30, "tempSource": 0, "dhwMode": "water",
        "bleSensorAddr": "", "DispActBright": 255, "DispDimBright": 150, "DispDimTout": 30, "DispOffTout": 60,
        "scheduleEn": false, "schedule": "{}", "sleepDisable": false})";

constexpr std::array<std::pair<std::string_view, HeatingMode>, 4> kModes = {{
    {"off", HeatingMode::Off},
    {"heat", HeatingMode::Heat},
    {"cool", HeatingMode::Cool},
    {"manual", HeatingMode::Manual},
}};
constexpr std::array<std::pair<std::string_view, bool>, 2> kWaterModes = {{{"off", false}, {"water", true}}};
// By the value of tempSource.
constexpr std::array<SensorSource, 4> kSources = {SensorSource::BuiltIn, SensorSource::Mqtt, SensorSource::Bluetooth,
                                                  SensorSource::External};
constexpr std::array<std::pair<std::string_view, BoilerLink>, 4> kLinks = {{
    {"ok", BoilerLink::Answering},
    {"silent", BoilerLink::Silent},
    {"lost", BoilerLink::Lost},
    {"never", BoilerLink::Lost},
}};

template <typename Table>
auto look_up(const Table& table, std::string_view name) {
    const auto found = std::find_if(table.begin(), table.end(), [&](const auto& entry) { return entry.first == name; });
    if (found == table.end()) {
        throw std::runtime_error("unknown word in the data: " + std::string(name));
    }
    return found->second;
}

float number_or_unknown(const Json& value) {
    return value.is_null() ? screen::kUnknown : static_cast<float>(value.number());
}
std::string_view text_or_empty(const Json& value) {
    return value.is_null() ? std::string_view() : std::string_view(value.text());
}

// CH max in effect, "cap" in specs/01-heating-control.md, 4.8.
float highest_flow_target_c(const Json& limits) {
    const double boiler = std::min(limits["max_tset"].number(), limits["ch_upper"].number());
    const double user = limits["ch_max"].number();
    return static_cast<float>(user > 10.0 && user < boiler ? user : boiler);
}

}  // namespace

Thermostat::Thermostat(Json input) : input_(std::move(input)) {
    Json settings = Json::parse(kDefaultSettings);
    settings.merge(input_["settings"]);
    input_.set("settings", std::move(settings));
    forget_stored();
}

screen::HeatingView Thermostat::heating() const {
    const Json& settings = input_["settings"];
    const Json& values = input_["values"];
    return {.mode = look_up(kModes, settings["chMode"].text()),
            .room_c = number_or_unknown(values["room"]),
            .flow_c = number_or_unknown(values["flow"]),
            .room_target_c = static_cast<float>(settings["roomSp"].number()),
            .room_target_min_c = static_cast<float>(settings["RoomSpMin"].number()),
            .room_target_max_c = static_cast<float>(settings["RoomSpMax"].number()),
            .room_target_step_c = static_cast<float>(settings["RoomSpStep"].number()),
            .flow_target_c = static_cast<float>(settings["manualSetpoint"].number()),
            .flow_target_max_c = highest_flow_target_c(input_["limits"])};
}

screen::WaterView Thermostat::water() const {
    const Json& settings = input_["settings"];
    return {.is_on = look_up(kWaterModes, settings["dhwMode"].text()),
            .temperature_c = number_or_unknown(input_["values"]["dhw"]),
            .target_c = static_cast<float>(settings["dhwSp"].number()),
            .target_min_c = 30.0F,  // spec 05d
            .target_max_c = 80.0F};
}

screen::NetworkView Thermostat::network() const {
    const Json& network = input_["network"];
    screen::NetworkView view{.station_address = text_or_empty(network["ip"]),
                             .setup_address = text_or_empty(network["setup_ip"]),
                             .stored_name = std::nullopt};
    if (!network["ssid"].is_null()) {
        view.stored_name = network["ssid"].text();
    }
    return view;
}

// With the rules of core/, as in the application.
screen::BoilerView Thermostat::boiler() {
    const Json& flags = input_["flags"];
    link::BoilerModel model;
    model.ch_active = flags["heating"].truth();
    model.flame = flags["flame"].truth();
    const screen::BoilerLink link = look_up(kLinks, input_["opentherm"].text());
    const LinkNow now{.boiler_lost = link == screen::BoilerLink::Lost, .cooling_requested = flags["cooling"].truth()};
    return {.link = link,
            .can_cool = flags["coolcap"].truth(),
            .activity = heating_action(input_["settings"]["chMode"].text(), model, now),
            .fault = flags["fault"].truth(),
            .service = flags["service"].truth()};
}

std::string_view Thermostat::trouble() {
    const Json& flags = input_["flags"];
    const Json& mqtt = input_["mqtt"];
    const TroubleSigns signs = {
        .boiler_lost = look_up(kLinks, input_["opentherm"].text()) == screen::BoilerLink::Lost,
        .boiler_fault = flags["fault"].truth(),
        .boiler_service = flags["service"].truth(),
        .room_is_known = is_room_known(),
        .mqtt_in_use = mqtt["configured"].truth() && mqtt["started"].truth(),
        .mqtt_connected = mqtt["connected"].truth(),
    };
    const BoilerFaults faults(static_cast<std::uint8_t>(input_["asf"].whole()));
    trouble_ = TroubleLine(first_trouble(signs, kNoOwnTrouble),
                           {.fault_code = static_cast<std::uint8_t>(input_["fault_code"].whole()),
                            .faults = faults.text(),
                            .mqtt_error = text_or_empty(mqtt["error"])});
    return trouble_.text();
}

bool Thermostat::is_room_known() const {
    const Json& flags = input_["flags"];
    return flags["sensor_ok"].truth() && !flags["sensor_hold"].truth();
}

screen::BluetoothView Thermostat::bluetooth() {
    const Json& bluetooth = input_["ble"];
    found_sensors_.clear();
    for (const Json& address : bluetooth["found"].list()) {
        found_sensors_.emplace_back(address.text());
    }
    return {.is_scanning = bluetooth["scanning"].truth(),
            .stored_address = input_["settings"]["bleSensorAddr"].text(),
            .found = found_sensors_};
}

// Kept from one call to the next, as the screen reads the points of the last View until then.
screen::ScheduleView Thermostat::schedule() {
    const Json& settings = input_["settings"];
    if (week_.text() != settings["schedule"].text()) {
        week_ = StoredWeek(settings["schedule"].text());
    }
    return week_.view(settings["scheduleEn"].truth());
}

screen::WifiView Thermostat::wifi() {
    const Json& scan = input_["wifi_scan"];
    networks_.clear();
    if (scan.is_text()) {
        return {.scan = screen::WifiScan::Running, .found = {}, .needs_password = {}};
    }
    if (scan.is_list()) {
        for (const Json& name : scan.list()) {
            networks_.emplace_back(name.text());
        }
    }
    return {
        .scan = scan.is_list() ? screen::WifiScan::Done : screen::WifiScan::None,
        .found = networks_,
        .needs_password = {},
    };
}

// Without "schedule_pass" the application has not looked for the next point yet.
screen::SystemView Thermostat::system() {
    constexpr std::uint32_t kMsPerSecond = 1000;
    constexpr int kWhole = 100;
    const Json& sensor = input_["ble"];
    const int lost = sensor["lost"].whole();
    const int packets = lost + sensor["received"].whole();
    const Json& time = input_["time"];
    local_time_ = time.is_null() ? "" : time.text();
    std::replace(local_time_.begin(), local_time_.end(), 'T', ' ');
    return {.firmware_version = "3.0.0",
            .uptime_s = static_cast<std::uint32_t>(input_["uptime_s"].whole()) + (running_ms_ / kMsPerSecond),
            .local_time = local_time_,
            .may_sleep = !input_["settings"]["sleepDisable"].truth(),
            .bluetooth_sensor = {.signal_dbm = static_cast<std::int16_t>(sensor["rssi"].whole()),
                                 .battery_mv = static_cast<std::uint16_t>(sensor["battery_mv"].whole()),
                                 .battery_percent = static_cast<std::uint8_t>(sensor["battery_pct"].whole()),
                                 .packet_loss_percent =
                                     static_cast<std::uint8_t>(packets == 0 ? 0 : lost * kWhole / packets)},
            .next_point = input_.find("schedule_pass") == nullptr ? screen::NextPointView() : week_.next(local_time_),
            .trouble = trouble()};
}

void Thermostat::change(const Json& input) {
    input_.merge(input);
    if (input.find("uptime_s") != nullptr) {
        running_ms_ = 0;
    }
}

screen::DisplayView Thermostat::display() const {
    const Json& settings = input_["settings"];
    return {.brightness = static_cast<std::uint8_t>(settings["DispActBright"].whole()),
            .dimmed_brightness = static_cast<std::uint8_t>(settings["DispDimBright"].whole()),
            .dim_after_s = static_cast<std::uint8_t>(settings["DispDimTout"].whole()),
            .off_after_s = static_cast<std::uint8_t>(settings["DispOffTout"].whole())};
}

std::int64_t Thermostat::brightness() const {
    return input_["settings"][shows_dimmed_brightness_ ? "DispDimBright" : "DispActBright"].whole();
}

screen::View Thermostat::view() {
    return {.heating = heating(),
            .water = water(),
            .boiler = boiler(),
            .pause = {},  // the original has no burner protection
            .room_sensor = {.source = kSources.at(static_cast<std::size_t>(input_["settings"]["tempSource"].whole())),
                            .works = is_room_known()},
            .bluetooth = bluetooth(),
            .network = network(),
            .schedule = schedule(),
            .wifi = wifi(),
            .display = display(),
            .system = system()};
}

Json Thermostat::stored() const {
    Json changed = Json::parse("{}");
    for (const auto& [key, value] : input_["settings"].members()) {
        const Json* old = before_.find(key);
        if (old == nullptr || old->to_text() != value.to_text()) {
            changed.set(key, value);
        }
    }
    return changed;
}

void Thermostat::store(const std::string& key, Json value) {
    Json settings = input_["settings"];
    settings.set(key, std::move(value));
    input_.set("settings", std::move(settings));
}

void Thermostat::set_heating_mode(HeatingMode mode) {
    const auto* const found =
        std::find_if(kModes.begin(), kModes.end(), [&](const auto& entry) { return entry.second == mode; });
    store("chMode", Json(std::string(found->first)));
}

void Thermostat::set_room_target(float target_c) {
    store("roomSp", Json(static_cast<double>(target_c)));
}
void Thermostat::set_flow_target(float target_c) {
    store("manualSetpoint", Json(static_cast<double>(target_c)));
}
void Thermostat::set_water_on(bool on) {
    store("dhwMode", Json(std::string(on ? "water" : "off")));
}
void Thermostat::set_water_target(float target_c) {
    store("dhwSp", Json(static_cast<double>(target_c)));
}
void Thermostat::set_sensor_source(SensorSource source) {
    const auto* const found = std::find(kSources.begin(), kSources.end(), source);
    store("tempSource", Json(static_cast<double>(found - kSources.begin())));
}
void Thermostat::set_bluetooth_sensor(std::string_view address) {
    store("bleSensorAddr", Json(std::string(address)));
}
void Thermostat::set_wifi(std::string_view name, std::string_view password) {
    requests_.push_back("wifi " + std::string(name) + ' ' + std::string(password));
}
void Thermostat::reset(screen::ResetKind kind) {
    requests_.push_back("reset " + std::to_string(static_cast<int>(kind)));
}
void Thermostat::set_sleep_allowed(bool allowed) {
    store("sleepDisable", Json::parse(allowed ? "false" : "true"));
}
void Thermostat::set_schedule_on(bool on) {
    store("scheduleEn", Json::parse(on ? "true" : "false"));
}
void Thermostat::delete_schedule_point(screen::Weekday day, std::size_t index) {
    week_.remove(day, index);
    store("schedule", Json(week_.text()));
}
bool Thermostat::add_schedule_point(const screen::NewSchedulePoint& point) {
    week_.add(point);
    store("schedule", Json(week_.text()));
    return true;
}
void Thermostat::set_brightness(std::uint8_t value) {
    store("DispActBright", Json(static_cast<double>(value)));
}
void Thermostat::set_dimmed_brightness(std::uint8_t value) {
    store("DispDimBright", Json(static_cast<double>(value)));
}
void Thermostat::set_dim_time(std::uint8_t seconds) {
    store("DispDimTout", Json(static_cast<double>(seconds)));
}
void Thermostat::set_off_time(std::uint8_t seconds) {
    store("DispOffTout", Json(static_cast<double>(seconds)));
}

}  // namespace ot3::screen_test
