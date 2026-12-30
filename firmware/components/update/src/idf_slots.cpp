#include "ot3/update_device/idf_slots.h"

#include <algorithm>
#include <array>

#include "esp_image_format.h"
#include "ot3/board/time.h"

namespace ot3::update {

namespace {

constexpr std::size_t kSectorBytes = 4096;

[[nodiscard]] SlotState state_of(const esp_partition_t* slot) {
    esp_ota_img_states_t state = ESP_OTA_IMG_UNDEFINED;
    if (esp_ota_get_state_partition(slot, &state) != ESP_OK) {
        return SlotState::None;
    }
    switch (state) {
        case ESP_OTA_IMG_NEW:
            return SlotState::New;
        case ESP_OTA_IMG_PENDING_VERIFY:
            return SlotState::OnTrial;
        case ESP_OTA_IMG_INVALID:
        case ESP_OTA_IMG_ABORTED:
            return SlotState::Removed;
        case ESP_OTA_IMG_VALID:
        case ESP_OTA_IMG_UNDEFINED:  // written by a tool that knows no trial
            break;
    }
    return SlotState::Confirmed;
}

[[nodiscard]] bool read_slot(const esp_partition_t* slot, FileFacts& facts) {
    std::array<std::uint8_t, kDescribedBytes> head{};
    return esp_partition_read(slot, 0, head.data(), head.size()) == ESP_OK && read_facts(head, facts);
}

/// Up to 5.5.5 ESP-IDF can read a program wrongly while something else writes to the flash, for example the driver of
/// the Wi-Fi. A later look tells whether it is really damaged.
constexpr int kMostTries = 3;
constexpr std::uint32_t kPauseMs = 200;  ///< erasing one sector lasts 45 ms, at most 400

template <typename Step>
[[nodiscard]] bool succeeds(const Step& step) {
    for (int i = 0; i < kMostTries; ++i) {
        if (i > 0) {
            board::wait_ms(kPauseMs);
        }
        if (step()) {
            return true;
        }
    }
    return false;
}

/// This slot starts next. The bootloader's list is read in the same way, so it is asked after the change. A wrong
/// answer must not lead to a second change at once: that one would write over the entry of the other slot.
/// ESP-IDF names the first slot also if it cannot read the list at all, so the slot must have an entry there too.
[[nodiscard]] bool choose(const esp_partition_t* slot) {
    const auto is_chosen = [slot] { return esp_ota_get_boot_partition() == slot && state_of(slot) != SlotState::None; };
    return succeeds([&] { return esp_ota_set_boot_partition(slot) == ESP_OK && succeeds(is_chosen); });
}

}  // namespace

IdfSlots::IdfSlots() : running_(esp_ota_get_running_partition()), other_(esp_ota_get_next_update_partition(nullptr)) {}

/// Read once: at the start no other task runs that could write, and after a change is_running() asks again.
SlotState IdfSlots::running_state() {
    return state_of(running_);
}

/// None is the only answer that a wrong read can make up.
SlotState IdfSlots::other_state() {
    SlotState state = SlotState::None;
    (void)succeeds([this, &state] {
        state = state_of(other_);
        return state != SlotState::None;
    });
    return state;
}

bool IdfSlots::read_other(FileFacts& facts) {
    return read_slot(other_, facts);
}

bool IdfSlots::read_running(FileFacts& facts) {
    return read_slot(running_, facts);
}

bool IdfSlots::is_other_complete() {
    const esp_partition_pos_t place = {.offset = other_->address, .size = other_->size};
    esp_image_metadata_t facts{};
    return succeeds([&] { return esp_image_verify(ESP_IMAGE_VERIFY_SILENT, &place, &facts) == ESP_OK; });
}

/// Normally the running program is also the one that the bootloader's list names. After damage to the list or to a slot
/// the bootloader may have started it for want of another; then a new program would start without a trial as soon as it
/// is complete.
bool IdfSlots::secure_running() {
    if (esp_ota_get_boot_partition() == running_ && running_state() == SlotState::Confirmed) {
        return true;
    }
    return choose(running_) && confirm_running();
}

bool IdfSlots::begin() {
    close();
    is_open_ = secure_running() && esp_ota_begin(other_, OTA_WITH_SEQUENTIAL_WRITES, &handle_) == ESP_OK;
    return is_open_;
}

bool IdfSlots::write(std::span<const std::uint8_t> part) {
    // In internal memory: from the PSRAM, ESP-IDF writes 32 bytes at a time, and everything stands still for each.
    std::array<std::uint8_t, kSectorBytes> sector{};
    while (is_open_ && !part.empty()) {
        const std::size_t length = std::min(part.size(), sector.size());
        std::copy_n(part.begin(), length, sector.begin());
        if (esp_ota_write(handle_, sector.data(), length) != ESP_OK) {
            close();
        }
        part = part.subspan(length);
    }
    return is_open_;
}

bool IdfSlots::finish() {
    const bool was_open = is_open_;
    is_open_ = false;  // esp_ota_end() gives the handle back in any case
    return was_open && (esp_ota_end(handle_) == ESP_OK || is_other_complete());
}

void IdfSlots::close() {
    if (is_open_) {
        is_open_ = false;
        (void)esp_ota_abort(handle_);
    }
}

bool IdfSlots::start_other() {
    const SlotState before = running_state();
    if (choose(other_)) {
        return true;
    }
    if (before != SlotState::New && before != SlotState::OnTrial) {
        // The entry of the other one may stand there all the same, if only the looks at it went wrong. So there is one
        // more after a longer time. At the end of a trial the record has to come first, see VersionGuard::stay().
        for (int i = 0; i < kMostTries; ++i) {
            board::wait_ms(kPauseMs);
        }
        (void)secure_running();
    }
    return false;
}

/// Asked after a change, as in choose().
bool IdfSlots::is_running(SlotState expected) {
    return succeeds([this, expected] { return running_state() == expected; });
}

bool IdfSlots::confirm_running() {
    return succeeds(
        [this] { return esp_ota_mark_app_valid_cancel_rollback() == ESP_OK && is_running(SlotState::Confirmed); });
}

/// A bootloader that does not know trial starts may not know "removed" either, so there the other slot is chosen anew.
/// That is also the way if the list has no entry for one of the slots, as after the first installation.
bool IdfSlots::leave_running() {
    // ESP-IDF marks the entry that holds now. Without one of its own, that would be the one of the other version.
    const SlotState state = running_state();
    const bool is_listed = state == SlotState::OnTrial || state == SlotState::Confirmed;
    if (is_listed && esp_ota_mark_app_invalid_rollback() == ESP_OK && is_running(SlotState::Removed)) {
        return true;
    }
    return start_other();
}

}  // namespace ot3::update
