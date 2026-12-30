#pragma once
#include <cstdint>
#define BLE_UUID_TYPE_128 128
struct ble_uuid_t {
    std::uint8_t type;
};
struct ble_uuid128_t {
    ble_uuid_t u;
    std::uint8_t value[16];
};
struct ble_gatt_error {
    std::uint16_t status;
    std::uint16_t att_handle;
};
struct ble_gatt_svc {
    std::uint16_t start_handle;
    std::uint16_t end_handle;
};
struct ble_gatt_chr {
    std::uint16_t def_handle;
    std::uint16_t val_handle;
};
struct os_mbuf;
struct ble_gatt_attr {
    std::uint16_t handle;
    std::uint16_t offset;
    os_mbuf* om;
};
using ble_gatt_disc_svc_fn = int(std::uint16_t conn_handle, const ble_gatt_error* error, const ble_gatt_svc* service,
                                 void* arg);
using ble_gatt_chr_fn = int(std::uint16_t conn_handle, const ble_gatt_error* error, const ble_gatt_chr* chr, void* arg);
using ble_gatt_attr_fn = int(std::uint16_t conn_handle, const ble_gatt_error* error, ble_gatt_attr* attr, void* arg);
int ble_gattc_disc_svc_by_uuid(std::uint16_t conn_handle, const ble_uuid_t* uuid, ble_gatt_disc_svc_fn* cb,
                               void* cb_arg);
int ble_gattc_disc_chrs_by_uuid(std::uint16_t conn_handle, std::uint16_t start_handle, std::uint16_t end_handle,
                                const ble_uuid_t* uuid, ble_gatt_chr_fn* cb, void* cb_arg);
int ble_gattc_read(std::uint16_t conn_handle, std::uint16_t attr_handle, ble_gatt_attr_fn* cb, void* cb_arg);
