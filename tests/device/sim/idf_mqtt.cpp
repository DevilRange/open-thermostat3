// The simulation has no MQTT library; the emulator shows the real one (tests/network/emulated/mqtt_check.py).
#include <esp_log.h>

#include <string_view>

#include "mqtt_part.h"
#include "note.h"
#include "sim/board.h"
#include "sim/kernel.h"

namespace ot3::network {

namespace {

Unit* visited_unit = nullptr;

}  // namespace

void start_mqtt(Unit& unit) {
    sim::Kernel::current().record("start_mqtt");
    visited_unit = &unit;
}
void pass_mqtt(const NetworkState& /*network*/) {
    if (visited_unit != nullptr && sim::Board::current().visitor()) {
        sim::Board::current().visitor()(*visited_unit);
    }
}
/// As mqtt_part.cpp does it.
void note_mqtt(std::string_view what, std::string_view detail) {
    ESP_LOGW("mqtt", "%.*s%.*s", static_cast<int>(what.size()), what.data(), static_cast<int>(detail.size()),
             detail.data());
}
MqttStatus mqtt_status() {
    return sim::Board::current().mqtt();
}

}  // namespace ot3::network
