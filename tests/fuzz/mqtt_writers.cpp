#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "fuzz_check.h"
#include "ot3/json_reader.h"
#include "ot3/mqtt_availability.h"
#include "ot3/mqtt_broker.h"
#include "ot3/mqtt_burner.h"
#include "ot3/mqtt_discovery.h"
#include "ot3/mqtt_log.h"
#include "ot3/mqtt_state.h"

namespace {

using namespace ot3;
using ot3::test::require;
using settings::Id;
using settings::Settings;
using enum ot3::JsonReading;

/// Takes values from the input; zeros when it is used up.
class Input {
public:
    Input(const std::uint8_t* data, std::size_t size) : rest_(data, size) {}

    template <typename T>
    T take() {
        std::array<std::byte, sizeof(T)> bytes{};
        const std::size_t count = std::min(bytes.size(), rest_.size());
        if (count != 0) {
            std::memcpy(bytes.data(), rest_.data(), count);
        }
        rest_ = rest_.subspan(count);
        T value;
        std::memcpy(&value, bytes.data(), sizeof(T));
        return value;
    }
    bool flag() { return take<std::uint8_t>() % 2 == 1; }
    std::string text(std::size_t longest) {
        const std::size_t count = std::min({std::size_t{take<std::uint16_t>()} % (longest + 1), rest_.size()});
        const std::string result(rest_.begin(), rest_.begin() + static_cast<std::ptrdiff_t>(count));
        rest_ = rest_.subspan(count);
        return result;
    }
    template <typename T>
    std::optional<T> maybe() {
        return flag() ? std::optional<T>(take<T>()) : std::nullopt;
    }
    [[nodiscard]] bool empty() const { return rest_.empty(); }

private:
    std::span<const std::uint8_t> rest_;
};

/// Any setting with any value, also those that no page would send.
void change_settings(Settings& settings, Input& input) {
    const std::size_t changes = input.take<std::uint8_t>() % 32;
    for (std::size_t i = 0; i < changes; ++i) {
        const auto id = static_cast<Id>(input.take<std::uint8_t>() % settings::kCount);
        const std::string text = input.text(600);
        settings::Value value;
        switch (settings::type_of(id)) {
            case settings::Type::Flag:
                value = input.flag();
                break;
            case settings::Type::Byte:
                value = input.take<std::uint8_t>();
                break;
            case settings::Type::Whole:
                value = input.take<std::int32_t>();
                break;
            case settings::Type::Number:
                value = input.take<float>();
                break;
            case settings::Type::Text:
                value = std::string_view(text);
                break;
        }
        static_cast<void>(settings.set(id, value));  // refused if there is no room
    }
}

link::BoilerValue boiler_value(Input& input) {
    return {.value = input.take<float>(), .state = static_cast<link::ValueState>(input.take<std::uint8_t>() % 3)};
}

mqtt::SourceReport source(Input& input) {
    return {.selected = input.flag(),
            .connected = input.flag(),
            .temperature_c = input.take<float>(),
            .last_seen_s = input.maybe<std::uint32_t>()};
}

mqtt::BluetoothReport bluetooth(Input& input) {
    return {.connected = input.flag(),
            .battery_mv = input.maybe<std::uint16_t>(),
            .battery_percent = input.maybe<std::uint8_t>(),
            .humidity_percent = input.maybe<std::uint8_t>(),
            .temperature_c = input.take<float>(),
            .packet_loss_percent = input.take<std::uint8_t>(),
            .rssi_dbm = input.maybe<std::int8_t>(),
            .last_seen_s = input.maybe<std::uint32_t>()};
}

control::BurnerReport burner(Input& input) {
    control::BurnerReport report;
    report.is_on = input.flag();
    report.phase = static_cast<control::BurnerPhase>(input.take<std::uint8_t>() % 4);
    report.aside = static_cast<control::AsideCase>(input.take<std::uint8_t>() % 16);
    report.hint = static_cast<control::BurnerHint>(input.take<std::uint8_t>() % 5);
    report.cap_c = input.take<std::uint8_t>();
    report.pause_count =
        static_cast<std::uint8_t>(input.take<std::uint8_t>() % (control::BurnerReport::kMostPauses + 1));
    report.pauses[0] = {.held_minutes = input.take<std::uint16_t>(),
                        .end = static_cast<control::PauseEnd>(input.take<std::uint8_t>() % 9)};
    report.now_s = input.take<std::uint32_t>();
    report.pause = {.reason = static_cast<control::PauseReason>(input.take<std::uint8_t>() % 2),
                    .burn_ended_by = static_cast<control::BurnEnd>(input.take<std::uint8_t>() % 2),
                    .until_is = static_cast<control::PauseUntil>(input.take<std::uint8_t>() % 2),
                    .burn_minutes = input.take<std::uint16_t>(),
                    .asked_at_start_tenths_c = input.take<std::int16_t>(),
                    .starts_at_tenths_c = input.take<std::int16_t>(),
                    .room_limit_tenths_c = input.take<std::int16_t>(),
                    .until_s = input.take<std::uint32_t>(),
                    .rest_until_s = input.take<std::uint32_t>()};
    report.day = {.hours = input.take<std::uint8_t>(),
                  .pauses = input.take<std::uint16_t>(),
                  .paused_minutes = input.take<std::uint16_t>(),
                  .heating_starts = input.take<std::uint16_t>(),
                  .burn_average_minutes = input.take<std::uint16_t>()};
    return report;
}

mqtt::LiveValues live_values(Input& input) {
    mqtt::LiveValues live;
    live.room = {.raw_c = input.take<float>(), .valid = input.flag(), .ready = input.flag(), .failed = input.flag()};
    live.room_filtered_c = input.take<float>();
    live.outside_c = input.take<float>();
    live.flow_setpoint_c = input.take<float>();
    live.boiler_lost = input.flag();
    live.boiler.fault_flags = input.take<std::uint8_t>();
    live.integral = input.maybe<float>();
    live.wired_c = input.maybe<float>();
    live.builtin_c = input.maybe<float>();
    if (input.flag()) {
        live.bluetooth = bluetooth(input);
    }
    for (mqtt::SourceReport* report : {&live.pushed_room, &live.builtin, &live.wired, &live.pushed_outside,
                                       &live.diyless, &live.open_weather_map, &live.weather_api}) {
        *report = source(input);
    }
    for (link::BoilerValue* value : {&live.boiler.flow_c, &live.boiler.return_c, &live.boiler.dhw_c,
                                     &live.boiler.dhw2_c, &live.boiler.outside_c, &live.boiler.pressure_bar}) {
        *value = boiler_value(input);
    }
    live.boiler.exhaust_c = input.take<std::int16_t>();
    live.boiler.ch_upper_c = input.take<std::uint8_t>();
    live.boiler.max_ch_setpoint_c = input.take<std::uint8_t>();
    live.boiler.cooling_supported = input.flag();
    live.hold = {.mode = static_cast<schedule::HoldMode>(input.take<std::uint8_t>() % 4),
                 .temperature_c = input.take<float>(),
                 .until_s = input.take<std::int64_t>()};
    live.room_fallback = input.flag();
    live.display.ambient_light = input.take<std::uint16_t>();
    live.cooling_requested = input.flag();
    live.uptime_s = input.take<std::uint32_t>();
    live.wifi_rssi_dbm = input.maybe<std::int32_t>();
    live.burner = burner(input);
    const std::optional<std::uint32_t> unix_s = input.maybe<std::uint32_t>();  // as the clock of the thermostat
    live.burner_times = mqtt::BurnerClock().tell(live.burner, unix_s);
    live.burner_was_announced = input.flag();
    return live;
}

/// Lets `write` fill a buffer of any size and one that is large enough. The buffers come from the heap, so that the
/// sanitizer sees every character behind their end. The two results have to be equal, or the small one is nothing.
template <typename Write>
std::string check(std::size_t small_size, const Write& write) {
    std::vector<char> large(32768);
    const std::optional<std::string_view> whole = write(std::span<char>(large));
    require(whole.has_value());
    std::vector<char> small(small_size);
    const std::optional<std::string_view> part = write(std::span<char>(small));
    require(part.has_value() == (whole->size() <= small.size()));
    require(!part.has_value() || *part == *whole);
    return std::string(*whole);
}

std::vector<link::TrafficEntry> traffic(Input& input) {
    std::vector<link::TrafficEntry> entries;
    while (!input.empty() && entries.size() < 100) {
        entries.push_back(
            {.time_ms = input.take<std::uint32_t>(), .word = input.take<std::uint32_t>(), .from_boiler = input.flag()});
    }
    return entries;
}

void check_discovery(const Settings& settings, const mqtt::LiveValues& live, const mqtt::MqttDeviations& fixes,
                     std::size_t small_size) {
    const mqtt::DeviceId id{mqtt::MacAddress{0xA1, 0xB2, 0xC3, 0xD4, 0xE5, 0xF6}};
    const mqtt::Origin origin{.name = "a", .url = "b", .version = "c"};
    mqtt::AnnouncedFacts facts = mqtt::facts_to_announce(settings, live, fixes);
    facts.builtin_with_any_source = true;
    const mqtt::Announcer announcer(id, origin, facts);
    for (std::size_t i = 0; i < mqtt::kAnnouncements + mqtt::kOwnAnnouncements; ++i) {
        const std::string text =
            check(small_size, [&](std::span<char> buffer) { return announcer.message(i, buffer); });
        require((text.empty() && !announcer.is_offered(i)) || (is_json(text, AsTheOriginal) && text.size() <= 2048));
    }
}

}  // namespace

/// Nothing is refused here, so there is no count of accepted inputs: every input makes settings and live values. All
/// messages have to be valid JSON and to stay within their buffer.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    Input input(data, size);
    const std::size_t small_size = input.take<std::uint16_t>() % 4096;
    std::array<bool, sizeof(mqtt::MqttDeviations)> switches{};
    std::ranges::generate(switches, [&input] { return input.flag(); });
    const auto fixes = std::bit_cast<mqtt::MqttDeviations>(switches);
    const auto settings = std::make_unique<Settings>();
    change_settings(*settings, input);
    const mqtt::LiveValues live = live_values(input);
    const mqtt::DeviceId id{mqtt::MacAddress{0xA1, 0xB2, 0xC3, 0xD4, 0xE5, 0xF6}};

    require(is_json(
        check(small_size,
              [&](std::span<char> buffer) { return mqtt::write_state(id, *settings, live, true, fixes, buffer); }),
        AsTheOriginal));
    require(is_json(check(small_size, [&](std::span<char> buffer) { return mqtt::write_schedule(*settings, buffer); }),
                    AsTheOriginal));
    require(is_json(check(small_size,
                          [&](std::span<char> buffer) {
                              return mqtt::write_availability(mqtt::availability_of(*settings, live, fixes), fixes,
                                                              buffer);
                          }),
                    AsTheOriginal));
    static_cast<void>(
        check(small_size, [&](std::span<char> buffer) { return mqtt::write_address(*settings, buffer); }));
    check_discovery(*settings, live, fixes, small_size);

    const mqtt::LogFormat format = mqtt::log_format(input.take<std::uint8_t>() % 6);
    const bool all_digits = input.flag();
    const std::vector<link::TrafficEntry> entries = traffic(input);
    const std::string log =
        check(small_size, [&](std::span<char> buffer) { return mqtt::write_log(format, entries, all_digits, buffer); });
    require(log.size() <= mqtt::log_size(entries.size()));
    require((format != mqtt::LogFormat::List && format != mqtt::LogFormat::ListWithTime) || log.empty() ||
            is_json(log, AsTheOriginal));
    return 0;
}
