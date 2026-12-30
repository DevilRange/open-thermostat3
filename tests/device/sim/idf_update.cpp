// The two slots for a program and the web server's answer to itself, for the update from a file (F08). What the real
// functions do with the flash is tested in tests/update/ on ESP-IDF's own code.
#include <esp_mac.h>
#include <esp_ota_ops.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include "ot3/update_device/idf_slots.h"
#include "sim/board.h"
#include "sim/kernel.h"
#include "web_self_test.h"

using ot3::sim::Board;
using ot3::sim::Kernel;

const esp_partition_t* esp_ota_get_running_partition() {
    static const esp_partition_t partition{.size = 0x200000, .label = "app0"};
    return &partition;
}

esp_err_t esp_efuse_mac_get_default(std::uint8_t* address) {
    std::fill_n(address, 6, std::uint8_t{2});
    return ESP_OK;
}

namespace ot3::update {
namespace {

void describe(FileFacts& facts, std::string_view version, std::uint8_t build) {
    facts = {};
    (void)facts.version.append(version);
    (void)facts.project.append("open_thermostat3");
    facts.build.fill(build);
}

bool does_other_work() {
    return Board::current().other_slot_works(Kernel::current().now_ms());
}

}  // namespace

bool is_web_server_answering() {
    return Board::current().web_answers();
}

IdfSlots::IdfSlots() : running_(esp_ota_get_running_partition()), other_(nullptr) {}

void IdfSlots::close() {}

SlotState IdfSlots::running_state() {
    return Board::current().new_version() ? SlotState::OnTrial : SlotState::Confirmed;
}

SlotState IdfSlots::other_state() {
    return SlotState::Confirmed;
}

bool IdfSlots::read_running(FileFacts& facts) {
    describe(facts, "simulated", 1);
    return true;
}

bool IdfSlots::read_other(FileFacts& facts) {
    describe(facts, "before", 2);
    facts.is_vendors = Board::current().vendors_in_other_slot();
    return true;
}

bool IdfSlots::is_other_complete() {
    return does_other_work();
}

bool IdfSlots::begin() {
    Kernel::current().record("update: begin");
    return true;
}

bool IdfSlots::write(std::span<const std::uint8_t> /*part*/) {
    return true;
}

bool IdfSlots::finish() {
    return true;
}

bool IdfSlots::start_other() {
    if (!does_other_work()) {
        return false;
    }
    Kernel::current().record("update: the other version is chosen");
    return true;
}

bool IdfSlots::confirm_running() {
    Kernel::current().record("esp_ota_mark_app_valid_cancel_rollback");
    Board::current().confirm_version();
    return true;
}

bool IdfSlots::leave_running() {
    constexpr TickType_t kCheckOfOtherVersion = pdMS_TO_TICKS(1000);
    Kernel::current().record("update: this version is left");
    vTaskDelay(kCheckOfOtherVersion);
    Kernel::current().record("update: the other version is checked");
    return does_other_work();
}

}  // namespace ot3::update
