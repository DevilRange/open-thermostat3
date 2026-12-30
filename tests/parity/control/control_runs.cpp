#include "control_runs.h"

#include <string>
#include <utility>
#include <vector>

#include "control_bench.h"
#include "ot3/ot_data_id.h"

namespace ot3::test {

namespace {

constexpr std::uint32_t kClockStartMs = 5000;
constexpr std::uint16_t kCanCool = 0x0500;  // ID 3: hot water and cooling

using Events = std::vector<std::pair<std::string, json::Value>>;

/// The events of one pass of a long run, in the order of the vector file: "first", each due entry of "every", then
/// "at". Only "at" replaces events of the same name.
Events events_of(const json::Value& sequence, std::uint32_t pass) {
    Events events;
    const auto append = [&events](const json::Value& entry) {
        events.insert(events.end(), entry.members().begin(), entry.members().end());
    };
    if (pass == 0) {
        append(sequence["first"]);
    }
    for (const json::Value& entry : sequence["every"].items()) {
        if (pass % entry["each"].integer<std::uint32_t>() == 0) {
            append(entry);
        }
    }
    for (const json::Value& entry : sequence["at"].items()) {
        if (entry[0].integer<std::uint32_t>() == pass) {
            std::erase_if(events, [&entry](const auto& event) { return entry[1].find(event.first) != nullptr; });
            append(entry[1]);
        }
    }
    return events;
}

}  // namespace

void run_passes(const json::Value& sequence, const Deviations& deviations, Comparison& comparison) {
    constexpr std::size_t kWaitColumn = 13;
    Bench bench(deviations, kClockStartMs);
    std::size_t row = 0;
    for (const json::Value& entry : sequence["passes"].items()) {
        comparison.at(sequence["name"].text(), row++);
        bench.pass(entry[0]);
        bench.compare(entry[1], 0, comparison);
        comparison.same("wait", entry[1][kWaitColumn], bench.wait_ms());
    }
}

void run_long(const json::Value& sequence, const Deviations& deviations, Comparison& comparison) {
    Bench bench(deviations, sequence["clock_at_start"].integer<std::uint32_t>());
    const auto dt_ms = sequence["dt"].integer<std::uint32_t>();
    const std::vector<json::Value>& rows = sequence["rows"].items();
    std::size_t next_row = 0;
    for (std::uint32_t pass = 0; pass < sequence["passes"].integer<std::uint32_t>(); ++pass) {
        bench.clock_ms += dt_ms;
        for (const auto& event : events_of(sequence, pass)) {
            bench.apply(json::Value(Events{event}));
        }
        bench.settings_pass();
        bench.control_step();
        if (next_row < rows.size() && rows[next_row][0].integer<std::uint32_t>() == pass) {
            comparison.at(sequence["name"].text(), pass);
            bench.compare(rows[next_row], 1, comparison);
            ++next_row;
        }
    }
    // Rows are recorded only where something changes, so the state between them is part of the vector.
    comparison.same("rows reached", json::Value(static_cast<double>(rows.size())), next_row);
}

void run_cooling(const json::Value& sequence, const Deviations& deviations, Comparison& comparison) {
    Bench bench(deviations, kClockStartMs);
    bench.settings.heating.mode = control::HeatingMode::Cool;
    bench.settings.heating.room_setpoint_c = 22.0F;
    bench.settings.heating.room_filter_factor = 1.0F;
    bench.settings.sensors.room_source = control::RoomSource::Pushed;
    bench.answer(link::MessageType::ReadAck, link::data_id::kBoilerConfiguration, kCanCool);
    bench.settings_pass();
    std::size_t row = 0;
    for (const json::Value& entry : sequence["passes"].items()) {
        comparison.at(sequence["name"].text(), row++);
        bench.pass(entry[0]);
        const control::Cooling& cooling = bench.controller().cooling();
        comparison.same("filtered room", entry[1], bench.controller().room().value());
        comparison.same("cooling call", entry[2], cooling.called());
        comparison.same("level", entry[3], cooling.level_percent());
        comparison.same("status byte", entry[4], bench.status());
        comparison.same("ID 7 request", entry[5].text(),
                        word_with(link::data_id::kCoolingLevel, {.cooling_level_percent = cooling.level_percent()}));
    }
}

void run_modes(const json::Value& rows, const Deviations& deviations, Comparison& comparison) {
    constexpr std::uint32_t kPushedLimitMs = 120'000;
    std::size_t row = 0;
    for (const json::Value& entry : rows.items()) {
        comparison.at(entry[0].text(), row++);
        const bool sensor_failed = entry[2].number() != 0;
        Bench bench(deviations, kClockStartMs);
        bench.settings.sensors.room_source = control::RoomSource::Pushed;
        bench.settings.sensors.outside_source = control::OutsideSource::Pushed;
        bench.answer(link::MessageType::ReadAck, link::data_id::kBoilerConfiguration, kCanCool);
        bench.settings_pass();  // from here on the pushed values count
        if (sensor_failed) {
            bench.clock_ms += kPushedLimitMs;  // no room value ever arrived
        } else {
            CHECK(bench.sensors.pushed_room().push(bench.clock_ms, 20.0F) == control::PushResult::Taken);
        }
        CHECK(bench.sensors.pushed_outside().push(bench.clock_ms, 4.0F) == control::PushResult::Taken);
        bench.clock_ms += 1000;
        bench.answer(link::MessageType::ReadAck, link::data_id::kBoilerTemperature, 0);
        bench.settings.heating.mode = mode_from_name(entry[0].text());
        bench.settings.hot_water.enabled = entry[1].text() == "water";
        bench.settings.heating.heat_on_sensor_failure = entry[3].number() != 0;
        bench.settings.heating.algorithm = static_cast<control::Algorithm>(entry[4].integer<int>());
        bench.settings.heating.room_setpoint_c = 22.0F;
        bench.settings.heating.manual_setpoint_c = 47.5F;
        bench.settings.heating.sensor_failure_setpoint_c = 38.5F;
        bench.settings.hot_water.setpoint_c = 52.0F;
        bench.settings_changed = true;
        bench.settings_pass();
        bench.control_step();

        const control::ModeDecision& mode = bench.sensors.orders().mode;
        comparison.same("CH enabled", entry[5], mode.ch_enable);
        comparison.same("manual", entry[6], mode.manual);
        comparison.same("manual setpoint", entry[7], mode.manual_setpoint_c);
        comparison.same("cooling allowed", entry[8], mode.cooling);
        comparison.same("DHW enabled", entry[9], bench.sensors.orders().hot_water.enabled);
        comparison.same("DHW setpoint", entry[10], bench.boiler.link().settings.dhw_setpoint_c);
        comparison.same("flow setpoint", entry[11], bench.controller().flow_setpoint());
        comparison.same("CH bit", entry[12], bench.requests().heating);
        comparison.same("status byte", entry[13], bench.status());
    }
}

}  // namespace ot3::test
