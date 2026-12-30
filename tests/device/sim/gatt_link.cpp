// Simulated NimBLE: a connection to one thermometer, and the search and the read over it.
#include "sim/gatt_link.h"

#include <host/ble_hs.h>

#include <algorithm>
#include <utility>

#include "sim/bluetooth_radio.h"
#include "sim/board.h"

struct os_mbuf {
    std::vector<std::uint8_t> bytes;
};

namespace ot3::sim {
namespace {

constexpr double kAnswerMs = 50.0;
constexpr double kLateMs = 40'000.0;

std::array<std::uint8_t, 6> written_order(const ble_addr_t& address) {
    std::array<std::uint8_t, 6> written{};
    std::ranges::reverse_copy(address.val, written.begin());
    return written;
}

}  // namespace

int GattLink::connect(const ble_addr_t& address, std::int32_t duration_ms, ble_gap_event_fn* receiver, void* argument) {
    if (!radio_.is_synced()) {
        return BLE_HS_ENOTSYNCED;
    }
    if (is_connecting_ || radio_.is_scanning()) {
        return is_connecting_ ? BLE_HS_EALREADY : BLE_HS_EBUSY;
    }
    if (is_open_) {
        return BLE_HS_ENOMEM;
    }
    receiver_ = receiver;
    argument_ = argument;
    is_connecting_ = true;
    ++attempt_;
    attempt_hangs_ = thermometer_.fault == StockThermometer::Fault::NeverConnects;
    if (attempt_hangs_) {
        return 0;
    }
    const bool is_there = written_order(address) == thermometer_.address &&
                          thermometer_.fault != StockThermometer::Fault::OutOfReach &&
                          thermometer_.fault != StockThermometer::Fault::LateConnection;
    kernel_.at(kernel_.now_ms() + (is_there ? kAnswerMs : duration_ms),
               [this, number = attempt_, is_there] { finish_attempt(number, is_there ? 0 : BLE_HS_ETIMEOUT); });
    return 0;
}

std::optional<std::uint16_t> GattLink::find(const ble_addr_t& address) const {
    return is_open_ && written_order(address) == thermometer_.address ? std::optional(handle_) : std::nullopt;
}

int GattLink::cancel() {
    if (!is_connecting_) {
        return BLE_HS_EALREADY;
    }
    if (attempt_hangs_) {
        return 0;
    }
    const int status = thermometer_.fault == StockThermometer::Fault::LateConnection ? 0 : BLE_HS_EAPP;
    kernel_.at(kernel_.now_ms() + kAnswerMs, [this, status, number = ++attempt_] { finish_attempt(number, status); });
    return 0;
}

void GattLink::finish_attempt(unsigned number, int status) {
    if (number != attempt_) {
        return;
    }
    is_connecting_ = false;
    is_open_ = status == 0;
    handle_ = static_cast<std::uint16_t>(handle_ + (is_open_ ? 1 : 0));
    if (is_open_ && thermometer_.fault == StockThermometer::Fault::NotReported) {
        return;
    }
    if (receiver_ == nullptr) {
        return;
    }
    radio_.post([this, status, handle = handle_] {
        ble_gap_event event{};
        event.type = BLE_GAP_EVENT_CONNECT;
        event.connect = {.status = status, .conn_handle = handle};
        static_cast<void>(receiver_(&event, argument_));
    });
}

int GattLink::terminate(std::uint16_t handle) {
    if (!is_open(handle)) {
        return BLE_HS_ENOTCONN;
    }
    if (thermometer_.fault != StockThermometer::Fault::NeverCloses) {
        close_after(thermometer_.fault == StockThermometer::Fault::ClosesLate ? kLateMs : kAnswerMs);
    }
    return 0;
}

void GattLink::close_after(double milliseconds) {
    kernel_.at(kernel_.now_ms() + milliseconds, [this, handle = handle_] {
        if (is_open(handle)) {
            end_connection();
        }
    });
}

void GattLink::end_connection() {
    is_open_ = false;
    if (waiting_) {
        radio_.post([answer = std::exchange(waiting_, {})] { answer(BLE_HS_ENOTCONN); });
    }
    radio_.post([this, handle = handle_] {
        ble_gap_event event{};
        event.type = BLE_GAP_EVENT_DISCONNECT;
        event.disconnect = {.reason = 0, .conn = {.conn_handle = handle}};
        static_cast<void>(receiver_(&event, argument_));
    });
}

void GattLink::reset(int reason) {
    if (is_connecting_) {
        finish_attempt(attempt_, reason);
    }
    if (is_open_) {
        end_connection();
    }
}

int GattLink::ask(std::uint16_t handle, StockThermometer::Fault silent, StockThermometer::Fault lost,
                  std::function<void(int status)> answer) {
    if (!is_open(handle)) {
        return BLE_HS_ENOTCONN;
    }
    waiting_ = std::move(answer);
    const StockThermometer::Fault fault = thermometer_.fault;
    if (fault == lost) {
        drop();
    } else if (fault != silent && fault != StockThermometer::Fault::Silent) {
        kernel_.at(kernel_.now_ms() + kAnswerMs, [this, handle] {
            if (is_open(handle) && waiting_) {
                radio_.post([reply = std::exchange(waiting_, {})] { reply(0); });
            }
        });
    }
    return 0;
}

}  // namespace ot3::sim

namespace {

using ot3::sim::Board;
using ot3::sim::Kernel;
using ot3::sim::StockThermometer;
using Fault = StockThermometer::Fault;

constexpr std::uint16_t kServiceFirst = 0x21;
constexpr std::uint16_t kServiceLast = 0x40;
constexpr std::uint16_t kValueHandle = 0x36;
constexpr std::uint16_t kReadNotPermitted = 0x102;

ot3::sim::GattLink& link() {
    return Board::current().radio().link();
}

Fault fault() {
    return link().thermometer().fault;
}

/// The 16 bits by which the identifiers of this thermometer differ.
long long short_name(const ble_uuid_t* uuid) {
    const auto& value = reinterpret_cast<const ble_uuid128_t*>(uuid)->value;
    return (value[13] << 8) | value[12];
}

}  // namespace

int ble_gap_connect(std::uint8_t own_addr_type, const ble_addr_t* peer_addr, std::int32_t duration_ms,
                    const ble_gap_conn_params* params, ble_gap_event_fn* cb, void* cb_arg) {
    Kernel::current().record("ble_gap_connect", {{"own_addr_type", own_addr_type},
                                                 {"peer_addr_type", peer_addr->type},
                                                 {"duration_ms", duration_ms},
                                                 {"usual_parameters", params == nullptr ? 1 : 0}});
    return link().connect(*peer_addr, duration_ms, cb, cb_arg);
}

int ble_gap_conn_cancel() {
    Kernel::current().record("ble_gap_conn_cancel");
    return link().cancel();
}

int ble_gap_conn_active() {
    return link().is_connecting() ? 1 : 0;
}

int ble_gap_conn_find_by_addr(const ble_addr_t* addr, ble_gap_conn_desc* out_desc) {
    const std::optional<std::uint16_t> handle = link().find(*addr);
    if (handle) {
        out_desc->conn_handle = *handle;
    }
    return handle ? 0 : BLE_HS_ENOTCONN;
}

int ble_gap_terminate(std::uint16_t conn_handle, std::uint8_t hci_reason) {
    Kernel::current().record("ble_gap_terminate", {{"reason", hci_reason}});
    return link().terminate(conn_handle);
}

int ble_gap_conn_rssi(std::uint16_t conn_handle, std::int8_t* out_rssi) {
    if (!link().is_open(conn_handle)) {
        return BLE_HS_ENOTCONN;
    }
    *out_rssi = link().thermometer().rssi_dbm;
    return 0;
}

int ble_gattc_disc_svc_by_uuid(std::uint16_t conn_handle, const ble_uuid_t* uuid, ble_gatt_disc_svc_fn* cb,
                               void* cb_arg) {
    Kernel::current().record("ble_gattc_disc_svc_by_uuid", {{"uuid", short_name(uuid)}});
    return link().ask(conn_handle, Fault::Silent, Fault::LostBeforeService, [=](int status) {
        ble_gatt_error error{.status = static_cast<std::uint16_t>(status), .att_handle = 0};
        const ble_gatt_svc service{.start_handle = kServiceFirst, .end_handle = kServiceLast};
        if (status == 0 && fault() != Fault::NoService) {
            static_cast<void>(cb(conn_handle, &error, &service, cb_arg));
        }
        error.status = status == 0 ? BLE_HS_EDONE : error.status;
        static_cast<void>(cb(conn_handle, &error, nullptr, cb_arg));
    });
}

int ble_gattc_disc_chrs_by_uuid(std::uint16_t conn_handle, std::uint16_t start_handle, std::uint16_t end_handle,
                                const ble_uuid_t* uuid, ble_gatt_chr_fn* cb, void* cb_arg) {
    Kernel::current().record("ble_gattc_disc_chrs_by_uuid",
                             {{"start", start_handle}, {"end", end_handle}, {"uuid", short_name(uuid)}});
    return link().ask(conn_handle, Fault::Silent, Fault::OutOfReach, [=](int status) {
        ble_gatt_error error{.status = static_cast<std::uint16_t>(status), .att_handle = 0};
        const ble_gatt_chr characteristic{.def_handle = kValueHandle - 1, .val_handle = kValueHandle};
        if (status == 0 && fault() != Fault::NoCharacteristic) {
            static_cast<void>(cb(conn_handle, &error, &characteristic, cb_arg));
        }
        error.status = status == 0 ? BLE_HS_EDONE : error.status;
        static_cast<void>(cb(conn_handle, &error, nullptr, cb_arg));
    });
}

int ble_gattc_read(std::uint16_t conn_handle, std::uint16_t attr_handle, ble_gatt_attr_fn* cb, void* cb_arg) {
    Kernel::current().record("ble_gattc_read", {{"handle", attr_handle}});
    return link().ask(conn_handle, Fault::SilentToRead, Fault::LostDuringRead, [=](int status) {
        if (status == 0 && fault() == Fault::RefusesRead) {
            status = kReadNotPermitted;
        }
        const ble_gatt_error error{.status = static_cast<std::uint16_t>(status), .att_handle = attr_handle};
        os_mbuf buffer{link().thermometer().value};
        ble_gatt_attr attribute{.handle = attr_handle, .offset = 0, .om = status == 0 ? &buffer : nullptr};
        static_cast<void>(cb(conn_handle, &error, &attribute, cb_arg));
    });
}

int ble_hs_mbuf_to_flat(const os_mbuf* om, void* flat, std::uint16_t max_len, std::uint16_t* out_copy_len) {
    constexpr int kTooLong = 4;
    const std::size_t size = std::min<std::size_t>(om->bytes.size(), max_len);
    std::copy_n(om->bytes.begin(), size, static_cast<std::uint8_t*>(flat));
    *out_copy_len = static_cast<std::uint16_t>(size);
    return size < om->bytes.size() ? kTooLong : 0;
}
