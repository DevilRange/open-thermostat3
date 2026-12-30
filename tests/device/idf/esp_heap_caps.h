// Stand-in for the header of ESP-IDF, only what the application uses. The structure is that of ESP-IDF 5.5.5.
#pragma once

#include <cstddef>
#include <cstdint>

inline constexpr std::uint32_t MALLOC_CAP_8BIT = 1U << 2U;
inline constexpr std::uint32_t MALLOC_CAP_DMA = 1U << 3U;
inline constexpr std::uint32_t MALLOC_CAP_INTERNAL = 1U << 11U;

struct multi_heap_info_t {
    std::size_t total_free_bytes;
    std::size_t total_allocated_bytes;
    std::size_t largest_free_block;
    std::size_t minimum_free_bytes;
    std::size_t allocated_blocks;
    std::size_t free_blocks;
    std::size_t total_blocks;
};

/// Always the values that a real unit has shown (docs/resource-budget.md).
inline void heap_caps_get_info(multi_heap_info_t* info, std::uint32_t /*caps*/) {
    *info = {.total_free_bytes = 152U << 10U,
             .total_allocated_bytes = 0,
             .largest_free_block = 64U << 10U,
             .minimum_free_bytes = 95U << 10U,
             .allocated_blocks = 0,
             .free_blocks = 0,
             .total_blocks = 0};
}
