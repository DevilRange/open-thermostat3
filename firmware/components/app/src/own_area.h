#pragma once

/// The partition `nvs1`, which no version of the original uses. Everything of ours is stored there and nothing in
/// `nvs`, which is nearly full (docs/features/F11, B.2).
namespace ot3::app::own_area {

inline constexpr const char* kPartition = "nvs1";

/// Right after nvs_flash_init(), before anything of ours is opened. Content that NVS cannot use is erased, never that
/// of `nvs`. False if nothing can be stored there: everything else works without it.
[[nodiscard]] bool start();

}  // namespace ot3::app::own_area
