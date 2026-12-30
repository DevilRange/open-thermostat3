#pragma once
#include <cstdint>
inline std::uint32_t efuse_hal_chip_revision() {
    return 2;
}
inline std::uint32_t efuse_hal_blk_version() {
    return 103;
}
inline bool efuse_hal_get_disable_wafer_version_major() {
    return false;
}
inline bool efuse_hal_get_disable_blk_version_major() {
    return false;
}
