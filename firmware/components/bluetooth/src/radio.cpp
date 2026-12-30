#include "ot3/bluetooth/radio.h"

#include <esp_err.h>
#include <esp_log.h>
#include <host/ble_gap.h>
#include <host/ble_hs.h>
#include <nimble/nimble_port.h>
#include <nimble/nimble_port_freertos.h>

#include <algorithm>

#include "nimble_address.h"

namespace ot3::bluetooth {
namespace {

constexpr const char* kTag = "bluetooth";

// Spec 05b, 7.1. Every packet is wanted, because its counter tells how many were lost.
constexpr std::uint16_t kScanInterval = 150;  // in units of 0.625 ms: 93.75 ms
constexpr std::uint16_t kScanWindow = 120;    // 75 ms

/// How often NimBLE has got in step with the radio. Not in the class, because its callback says nothing about whom it
/// is for.
std::atomic<std::uint32_t>& times_in_step() {
    static std::atomic<std::uint32_t> times = 0;
    return times;
}

void run_host(void* /*unused*/) {
    nimble_port_run();
    nimble_port_freertos_deinit();
}

void take_event(const ble_gap_event& event, void* radio) {
    if (event.type == BLE_GAP_EVENT_DISC) {
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-union-access): this type goes with this member
        const ble_gap_disc_desc& report = event.disc;
        static_cast<Radio*>(radio)->heard({
            .sender = written_order(report.addr),
            .rssi_dbm = report.rssi,
            .data = {report.data, report.length_data},
        });
    }
}

}  // namespace

void Radio::set_up() {
    queue_ = xQueueCreateStatic(kQueueEntries, sizeof(Packet), queue_memory_.data(), &queue_control_);
}

void Radio::start() {
    esp_log_level_set("BTDM_INIT", ESP_LOG_ERROR);
    // On this chip the controller logs as BLE_INIT, and one of its lines is the address of the unit (decision 80).
    esp_log_level_set("BLE_INIT", ESP_LOG_WARN);
    esp_log_level_set("NimBLE", ESP_LOG_ERROR);
    const esp_err_t result = nimble_port_init();
    if (result != ESP_OK) {
        ESP_LOGE(kTag, "the radio does not start: %s", esp_err_to_name(result));
        return;
    }
    ble_hs_cfg.sync_cb = [] { ++times_in_step(); };
    nimble_port_freertos_init(run_host);
    has_started_ = true;
}

bool Radio::is_ready() const {
    // After a reset was asked for NimBLE still says for a moment that it is in step.
    return has_started_ && ble_hs_synced() != 0 && reset_after_ != times_in_step();
}

bool Radio::is_connecting() const {
    return is_ready() && ble_gap_conn_active() != 0;
}

void Radio::reset() {
    reset_after_ = times_in_step();
    ble_hs_sched_reset(BLE_HS_ETIMEOUT_HCI);
}

bool Radio::start_scan(std::uint32_t duration_ms) {
    if (!is_ready()) {
        return false;
    }
    ble_gap_disc_params how{};
    how.itvl = kScanInterval;
    how.window = kScanWindow;
    how.passive = 1;
    const auto event = [](ble_gap_event* happened, void* radio) {
        take_event(*happened, radio);
        return 0;
    };
    return ble_gap_disc(BLE_OWN_ADDR_PUBLIC, static_cast<std::int32_t>(duration_ms), &how, event, this) == 0;
}

void Radio::stop_scan() const {
    if (is_scanning()) {
        static_cast<void>(ble_gap_disc_cancel());  // fails only if it has ended just now
    }
}

bool Radio::is_scanning() const {
    return is_ready() && ble_gap_disc_active() != 0;
}

std::optional<Packet> Radio::take_packet() {
    Packet packet;
    if (queue_ == nullptr || xQueueReceive(queue_, &packet, 0) != pdTRUE) {
        return std::nullopt;
    }
    return packet;
}

void Radio::heard(const sensors::Advertisement& advertisement) {
    if (advertisement.data.size() > Packet::kMostBytes ||
        sensors::read_packet(advertisement).kind == sensors::PacketKind::Ignored) {
        return;
    }
    Packet packet{
        .sender = advertisement.sender,
        .rssi_dbm = advertisement.rssi_dbm,
        .size = static_cast<std::uint8_t>(advertisement.data.size()),
    };
    std::ranges::copy(advertisement.data, packet.data.begin());
    static_cast<void>(xQueueSend(queue_, &packet, 0));
}

}  // namespace ot3::bluetooth
