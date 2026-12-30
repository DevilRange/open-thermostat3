#pragma once

#include <cstdint>
#include <span>

#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "ot3/update/slots.h"

namespace ot3::update {

/// The two slots by the functions of ESP-IDF. For one task at a time.
class IdfSlots final : public Slots {
public:
    IdfSlots();
    ~IdfSlots() { close(); }
    IdfSlots(const IdfSlots&) = delete;
    IdfSlots& operator=(const IdfSlots&) = delete;
    IdfSlots(IdfSlots&&) = delete;
    IdfSlots& operator=(IdfSlots&&) = delete;

    [[nodiscard]] SlotState running_state() override;
    [[nodiscard]] SlotState other_state() override;
    [[nodiscard]] bool read_other(FileFacts& facts) override;

    [[nodiscard]] bool begin() override;
    [[nodiscard]] bool write(std::span<const std::uint8_t> part) override;
    [[nodiscard]] bool finish() override;

    [[nodiscard]] bool start_other() override;
    [[nodiscard]] bool confirm_running() override;
    [[nodiscard]] bool leave_running() override;

    [[nodiscard]] bool read_running(FileFacts& facts);
    /// Reads the whole program in the other slot, which takes a second or so. False if it could not start.
    [[nodiscard]] bool is_other_complete();

private:
    [[nodiscard]] bool secure_running();
    [[nodiscard]] bool is_running(SlotState expected);
    void close();

    const esp_partition_t* running_;
    const esp_partition_t* other_;
    esp_ota_handle_t handle_ = 0;
    bool is_open_ = false;
};

}  // namespace ot3::update
