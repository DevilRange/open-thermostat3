#pragma once
#include <cstdint>
struct os_mbuf;
int ble_hs_synced();
using ble_hs_sync_fn = void();
struct FakeHostSettings {
    ble_hs_sync_fn* sync_cb;
};
inline FakeHostSettings ble_hs_cfg{};
void ble_hs_sched_reset(int reason);
int ble_hs_mbuf_to_flat(const os_mbuf* om, void* flat, std::uint16_t max_len, std::uint16_t* out_copy_len);
