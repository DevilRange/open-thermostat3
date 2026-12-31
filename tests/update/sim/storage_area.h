// The partition of a settings storage at the beginning of the simulated flash, for ESP-IDF's own code of the storage.
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>

#include "nvs_storage.hpp"
#include "sim/flash.h"

namespace ot3::test {

class StorageArea final : public nvs::Partition {
public:
    static constexpr std::size_t kPages = 5;  ///< as `nvs`, and as much as ours uses of `nvs1`
    static constexpr std::size_t kBytes = kPages * Flash::kSectorBytes;

    explicit StorageArea(Flash& flash) : flash_(flash) {}

    const char* get_partition_name() override { return "nvs"; }
    /// From now on nothing can be read.
    void lose() { is_lost_ = true; }

    esp_err_t read_raw(std::size_t from, void* to, std::size_t size) override {
        if (is_lost_) {
            return ESP_FAIL;
        }
        std::ranges::copy(flash_.read(from, size), static_cast<std::uint8_t*>(to));
        return ESP_OK;
    }
    esp_err_t read(std::size_t from, void* to, std::size_t size) override { return read_raw(from, to, size); }
    esp_err_t write_raw(std::size_t to, const void* from, std::size_t size) override {
        return flash_.write(to, {static_cast<const std::uint8_t*>(from), size}) ? ESP_OK : ESP_FAIL;
    }
    esp_err_t write(std::size_t to, const void* from, std::size_t size) override { return write_raw(to, from, size); }
    esp_err_t erase_range(std::size_t from, std::size_t size) override {
        return flash_.erase(from, size) ? ESP_OK : ESP_FAIL;
    }
    std::uint32_t get_address() override { return 0; }
    std::uint32_t get_size() override { return kBytes; }
    bool get_readonly() override { return false; }

private:
    bool is_lost_ = false;
    Flash& flash_;
};

}  // namespace ot3::test
