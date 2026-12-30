#pragma once
// The part of NimBLE that the firmware uses, with the names and values of ESP-IDF 5.5.5.
#include <cstdint>
#define BLE_GAP_EVENT_CONNECT 0
#define BLE_GAP_EVENT_DISCONNECT 1
#define BLE_GAP_EVENT_DISC 7
#define BLE_GAP_EVENT_DISC_COMPLETE 8
#define BLE_OWN_ADDR_PUBLIC 0x00
#define BLE_ADDR_PUBLIC 0x00
#define BLE_ERR_REM_USER_CONN_TERM 0x13
#define BLE_HS_EALREADY 2
#define BLE_HS_EINVAL 3
#define BLE_HS_ENOMEM 6
#define BLE_HS_ENOTCONN 7
#define BLE_HS_EAPP 9
#define BLE_HS_ETIMEOUT 13
#define BLE_HS_EDONE 14
#define BLE_HS_EBUSY 15
#define BLE_HS_ETIMEOUT_HCI 19
#define BLE_HS_ENOTSYNCED 22
struct ble_addr_t {
    std::uint8_t type;
    std::uint8_t val[6];  // the last byte of the address first
};
struct ble_gap_disc_desc {
    std::uint8_t event_type;
    std::uint8_t length_data;
    ble_addr_t addr;
    std::int8_t rssi;
    const std::uint8_t* data;
    ble_addr_t direct_addr;
};
struct ble_gap_conn_desc {
    std::uint16_t conn_handle;
};
struct ble_gap_event {
    std::uint8_t type;
    union {
        struct {
            int status;
            std::uint16_t conn_handle;
        } connect;
        struct {
            int reason;
            ble_gap_conn_desc conn;
        } disconnect;
        ble_gap_disc_desc disc;
        struct {
            int reason;
        } disc_complete;
    };
};
struct ble_gap_disc_params {
    std::uint16_t itvl;
    std::uint16_t window;
    std::uint8_t filter_policy;
    std::uint8_t limited : 1;
    std::uint8_t passive : 1;
    std::uint8_t filter_duplicates : 1;
    std::uint8_t disable_observer_mode : 1;
};
using ble_gap_event_fn = int(ble_gap_event* event, void* argument);
int ble_gap_disc(std::uint8_t own_addr_type, std::int32_t duration_ms, const ble_gap_disc_params* disc_params,
                 ble_gap_event_fn* cb, void* cb_arg);
int ble_gap_disc_cancel();
int ble_gap_disc_active();
struct ble_gap_conn_params;
int ble_gap_connect(std::uint8_t own_addr_type, const ble_addr_t* peer_addr, std::int32_t duration_ms,
                    const ble_gap_conn_params* params, ble_gap_event_fn* cb, void* cb_arg);
int ble_gap_conn_cancel();
int ble_gap_conn_active();
int ble_gap_conn_find_by_addr(const ble_addr_t* addr, ble_gap_conn_desc* out_desc);
int ble_gap_terminate(std::uint16_t conn_handle, std::uint8_t hci_reason);
int ble_gap_conn_rssi(std::uint16_t conn_handle, std::int8_t* out_rssi);
