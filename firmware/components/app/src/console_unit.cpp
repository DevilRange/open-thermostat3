// The console command `mac` (specs/05a, section 10).
#include <esp_mac.h>
#include <nvs.h>

#include <array>

#include "console_answer.h"
#include "console_commands.h"
#include "ot3/mqtt_topics.h"
#include "ot3/number_text.h"
#include "own_area.h"

namespace ot3::app {
namespace {

void say_used_entries(const char* partition) {
    nvs_stats_t entries{};
    if (nvs_get_stats(partition, &entries) != ESP_OK) {
        say(partition, ": cannot be read");
        return;
    }
    control::NumberBuffer used{};
    control::NumberBuffer total{};
    board::ConsolePort::write(partition);
    board::ConsolePort::write(": ");
    board::ConsolePort::write(
        control::write_number(static_cast<double>(entries.used_entries), control::Digits::Float, used));
    board::ConsolePort::write(" of ");
    board::ConsolePort::write(
        control::write_number(static_cast<double>(entries.total_entries), control::Digits::Float, total));
    say(" entries used");
}

}  // namespace

/// The address, and how full the two storages of settings are.
bool ConsoleCommands::show_unit(Words arguments) {
    if (!arguments.empty()) {
        return false;
    }
    mqtt::MacAddress mac{};
    static_cast<void>(esp_read_mac(mac.data(), ESP_MAC_WIFI_STA));  // fails only for an unknown kind of address
    say("MAC: ", mqtt::DeviceId(mac).client_id());
    say_used_entries(NVS_DEFAULT_PART_NAME);
    say_used_entries(own_area::kPartition);
    return true;
}

}  // namespace ot3::app
