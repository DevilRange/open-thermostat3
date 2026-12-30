// Simulated NimBLE: the host's task, the passive scan and packets. Recorded with the names and fields of
// specs/vectors/05e-bluetooth.json.
#include "sim/bluetooth_radio.h"

#include <esp_log.h>
#include <host/ble_hs.h>
#include <nimble/nimble_port.h>
#include <nimble/nimble_port_freertos.h>

#include <algorithm>
#include <utility>

#include "sim/board.h"

using ot3::sim::Board;
using ot3::sim::Kernel;

namespace ot3::sim {
namespace {

constexpr int kNotAllowed = 0x20C;  // "command disallowed" of the controller, as BLE_HS_HCI_ERR() gives it

}  // namespace

void BluetoothRadio::set_answering(bool answers) {
    answers_ = answers;
    if (!answers) {
        end_scan(scan_number_, BLE_HS_ENOTSYNCED);
        link_.drop();
    }
    post([this] { tell_in_step(); });
}

void BluetoothRadio::tell_in_step() const {
    if (is_synced() && ble_hs_cfg.sync_cb != nullptr) {
        ble_hs_cfg.sync_cb();
    }
}

void BluetoothRadio::send(const Broadcast& packet) {
    if (!scanning_) {
        if (!loses_packets_) {
            missed_.push_back(packet);
        }
        return;
    }
    events_.emplace_back([this, packet] {
        ble_gap_event event{};
        event.type = BLE_GAP_EVENT_DISC;
        event.disc = {};
        event.disc.length_data = static_cast<std::uint8_t>(packet.data.size());
        std::ranges::reverse_copy(packet.address, std::begin(event.disc.addr.val));
        event.disc.rssi = packet.rssi_dbm;
        event.disc.data = packet.data.data();
        static_cast<void>(receiver_(&event, argument_));
    });
}

void BluetoothRadio::start_host(std::function<void()> body) {
    constexpr int kPriority = 21;
    kernel_.create_task("nimble_host", kPriority, std::move(body));
}

void BluetoothRadio::run_host() {
    runs_ = true;
    tell_in_step();
    while (true) {
        static_cast<void>(kernel_.wait_for([this] { return !events_.empty(); }, std::nullopt));
        const std::function<void()> event = std::move(events_.front());
        events_.pop_front();
        event();
    }
}

int BluetoothRadio::start_scan(std::int32_t duration_ms, ble_gap_event_fn* receiver, void* argument) {
    if (!is_synced()) {
        return BLE_HS_ENOTSYNCED;
    }
    if (scanning_ || link_.is_connecting()) {
        return scanning_ ? BLE_HS_EALREADY : BLE_HS_EBUSY;
    }
    if (refused_scans_ > 0) {
        --refused_scans_;
        return BLE_HS_ENOTSYNCED;
    }
    receiver_ = receiver;
    argument_ = argument;
    scanning_ = true;
    for (const Broadcast& packet : std::exchange(missed_, {})) {
        send(packet);
    }
    if (reports_end_) {
        kernel_.at(kernel_.now_ms() + duration_ms, [this, number = ++scan_number_] { end_scan(number, 0); });
    }
    return 0;
}

int BluetoothRadio::cancel_scan() {
    if (!scanning_) {
        return BLE_HS_EALREADY;
    }
    if (refuses_ends_) {
        return kNotAllowed;
    }
    scanning_ = false;
    ++scan_number_;
    return 0;
}

void BluetoothRadio::wait_for_start() {
    if (start_takes_ms_ != 0U) {
        kernel_.wait_for([] { return false; }, start_takes_ms_);
    }
}

void BluetoothRadio::reset(int reason) {
    constexpr std::uint32_t kStartMs = 30;
    in_reset_ = true;
    refuses_ends_ = false;
    answers_ = answers_ && !std::exchange(silent_at_reset_, false);
    end_scan(scan_number_, 0);  // NimBLE says 0 here, whatever the reason
    link_.reset(reason);
    post([this] {
        kernel_.sleep_ms(kStartMs);
        in_reset_ = false;
        tell_in_step();
    });
}

void BluetoothRadio::end_scan(unsigned number, int reason) {
    if (!scanning_ || number != scan_number_ || refuses_ends_) {
        return;
    }
    scanning_ = false;
    events_.emplace_back([this, reason] {
        ble_gap_event event{};
        event.type = BLE_GAP_EVENT_DISC_COMPLETE;
        event.disc_complete.reason = reason;
        static_cast<void>(receiver_(&event, argument_));
    });
}

}  // namespace ot3::sim

void esp_log_level_set(const char* tag, esp_log_level_t level) {
    Kernel::current().record("esp_log_level_set", {{"tag", tag}, {"level", static_cast<int>(level)}});
}

esp_err_t nimble_port_init() {
    Kernel::current().record("nimble_port_init");
    Board::current().radio().wait_for_start();
    return Board::current().radio().starts() ? ESP_OK : ESP_FAIL;
}

void nimble_port_freertos_init(TaskFunction_t host_task_fn) {
    Kernel::current().record("nimble_port_freertos_init");
    Board::current().radio().start_host([host_task_fn] { host_task_fn(nullptr); });
}

void nimble_port_freertos_deinit() {
    Kernel::current().end_task();
}

void nimble_port_run() {
    Kernel::current().record("nimble_port_run");
    Board::current().radio().run_host();
}

int ble_hs_synced() {
    return Board::current().radio().is_synced() ? 1 : 0;
}

void ble_hs_sched_reset(int reason) {
    Kernel::current().record("ble_hs_sched_reset", {{"reason", reason}});
    Board::current().radio().post([reason] { Board::current().radio().reset(reason); });
}

int ble_gap_disc(std::uint8_t own_addr_type, std::int32_t duration_ms, const ble_gap_disc_params* disc_params,
                 ble_gap_event_fn* cb, void* cb_arg) {
    Kernel::current().record("ble_gap_disc", {{"own_addr_type", own_addr_type},
                                              {"duration_ms", duration_ms},
                                              {"interval", disc_params->itvl},
                                              {"window", disc_params->window},
                                              {"filter_policy", disc_params->filter_policy},
                                              {"limited", disc_params->limited},
                                              {"passive", disc_params->passive},
                                              {"filter_duplicates", disc_params->filter_duplicates}});
    return Board::current().radio().start_scan(duration_ms, cb, cb_arg);
}

int ble_gap_disc_cancel() {
    Kernel::current().record("ble_gap_disc_cancel");
    return Board::current().radio().cancel_scan();
}

int ble_gap_disc_active() {
    return Board::current().radio().is_scanning() ? 1 : 0;
}
