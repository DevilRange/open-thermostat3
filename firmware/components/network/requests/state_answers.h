#pragma once

#include "json_printer.h"
#include "ot3/network/readings.h"
#include "ot3/settings.h"

/// The answers of the addresses that programs and pages read (spec 03c, 4.3), one JSON object each.
namespace ot3::network {

using settings::Settings;

void write_config_state(JsonPrinter& json, const Settings& settings, const Readings& readings);
void write_schedule_state(JsonPrinter& json, const Settings& settings, const Readings& readings);
void write_sensor_config_state(JsonPrinter& json, const Settings& settings, const Readings& readings);

/// `/algo-state` (spec 04b, 4.8)
void write_hybrid_state(JsonPrinter& json, const Settings& settings, const Readings& readings);
/// `/last-scan-results`
void write_scan_results(JsonPrinter& json, const Settings& settings, const Readings& readings);
/// `/wifi-state`
void write_wifi_state(JsonPrinter& json, const Settings& settings, const Readings& readings);

/// `/burner-protection`, ours (F05). While it is off only the starts of the last 24 hours, in a reduced start nothing.
void write_burner_protection(JsonPrinter& json, const Settings& settings, const Readings& readings);
/// The member `burnerProtectionNow`, only while it is on.
void write_burner_now(JsonPrinter& json, const Readings& readings);

void write_system_status(JsonPrinter& json, const Settings& settings, const Readings& readings);
/// The same, with some settings.
void write_system_data(JsonPrinter& json, const Settings& settings, const Readings& readings);
void write_thermostat_state(JsonPrinter& json, const Settings& settings, const Readings& readings);

}  // namespace ot3::network
