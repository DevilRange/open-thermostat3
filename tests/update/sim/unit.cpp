// What the four source files of ESP-IDF call: flash, partitions, eFuse, checksums.
#include "sim/unit.h"

#include <algorithm>
#include <cstring>
#include <memory>
#include <vector>

#include "bootloader_flash_priv.h"
#include "esp_flash.h"
#include "esp_image_format.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "ot3/board/time.h"
#include "ot3/update/sha256.h"

extern "C" {
#include "bootloader_common.h"
#include "bootloader_config.h"
#include "bootloader_sha.h"
#include "bootloader_utility.h"

// The same source, built without the option for trial starts.
int old_get_selected_boot_partition(const bootloader_state_t* state);
[[noreturn]] void old_load_boot_image(const bootloader_state_t* state, int chosen);
}

namespace ot3::test {
namespace {

/// Thrown where the bootloader would jump into the program.
struct Started {
    std::uint32_t address;
};

struct NothingToStart {};

Unit* unit = nullptr;
std::uint32_t loaded_from = 0;

// ESP-IDF remembers the address of the running partition's entry for good. So the entries of the two slots change
// places when the other one runs.
std::array<esp_partition_t, 3> partitions{};

esp_partition_t entry_of_slot(int slot) {
    esp_partition_t entry{};
    entry.type = ESP_PARTITION_TYPE_APP;
    entry.subtype = ESP_PARTITION_SUBTYPE_OTA(slot);
    entry.address = static_cast<std::uint32_t>(Unit::kSlots.at(static_cast<std::size_t>(slot)));
    entry.size = Unit::kSlotBytes;
    entry.erase_size = Flash::kSectorBytes;
    return entry;
}

bool is_like(const esp_partition_t& entry, int type, int subtype) {
    return entry.type == type && (subtype == ESP_PARTITION_SUBTYPE_ANY || entry.subtype == subtype);
}

esp_err_t result(bool is_done) {
    return is_done ? ESP_OK : ESP_FAIL;
}

bool lies_within(const esp_partition_t& partition, std::size_t offset, std::size_t size) {
    return offset <= partition.size && size <= partition.size - offset;
}

}  // namespace

Unit::Unit() {
    unit = this;
    partitions[2] = esp_partition_t{};
    partitions[2].type = ESP_PARTITION_TYPE_DATA;
    partitions[2].subtype = ESP_PARTITION_SUBTYPE_DATA_OTA;
    partitions[2].address = kOtaData;
    partitions[2].size = 2 * Flash::kSectorBytes;
    partitions[2].erase_size = Flash::kSectorBytes;
    set_running(0);
}

Unit::~Unit() {
    unit = nullptr;
}

void Unit::set_running(int slot) {
    running_ = slot;
    partitions[0] = entry_of_slot(slot);
    partitions[1] = entry_of_slot(1 - slot);
}

void Unit::end_misreads() {
    if (misread.has_value() && mapped_reads > *misread) {
        misread.reset();
    }
}

std::optional<int> Unit::start() {
    end_misreads();
    const Alone alone(*this);
    return choose();
}

std::optional<int> Unit::choose() {
    bootloader_state_t state{};
    state.ota_info = {.offset = kOtaData, .size = 2 * Flash::kSectorBytes};
    for (std::size_t i = 0; i < kSlots.size(); ++i) {
        state.ota[i] = {.offset = static_cast<std::uint32_t>(kSlots.at(i)), .size = kSlotBytes};
    }
    state.app_count = kSlots.size();
    try {
        if (has_old_bootloader) {
            old_load_boot_image(&state, old_get_selected_boot_partition(&state));
        }
        const int chosen = bootloader_utility_get_selected_boot_partition(&state);
        bootloader_utility_load_boot_image(&state, chosen);
    } catch (const Started& started) {
        set_running(started.address == kSlots[0] ? 0 : 1);
        return running_;
    } catch (const NothingToStart&) {
        return std::nullopt;
    }
}

bool idf_accepts(int slot) {
    const esp_partition_pos_t place = {
        .offset = static_cast<std::uint32_t>(Unit::kSlots.at(static_cast<std::size_t>(slot))),
        .size = Unit::kSlotBytes};
    const auto facts = std::make_unique<esp_image_metadata_t>();
    return esp_image_verify(ESP_IMAGE_VERIFY, &place, facts.get()) == ESP_OK;
}

}  // namespace ot3::test

void ot3::board::wait_ms(std::uint32_t /*milliseconds*/) {
    test::Unit& unit = *test::unit;
    const bool is_misreading = unit.misread.has_value() && unit.mapped_reads > *unit.misread;
    if (is_misreading && unit.pauses_with_misreads > 0) {
        --unit.pauses_with_misreads;
        return;
    }
    unit.end_misreads();
}

using namespace ot3::test;

extern "C" {

esp_flash_t* esp_flash_default_chip = nullptr;

// Flash, as the bootloader's files reach it

esp_err_t bootloader_flash_read(size_t address, void* target, size_t size, bool) {
    if (!Flash::lies_within(address, size)) {
        return ESP_ERR_INVALID_ARG;
    }
    const auto bytes = unit->flash.read(address, size);
    std::memcpy(target, bytes.data(), bytes.size());
    return ESP_OK;
}
esp_err_t bootloader_flash_write(size_t address, void* source, size_t size, bool) {
    return result(unit->flash.write(address, {static_cast<const std::uint8_t*>(source), size}));
}
esp_err_t bootloader_flash_erase_sector(size_t sector) {
    return result(unit->flash.erase(sector * Flash::kSectorBytes, Flash::kSectorBytes));
}
const void* bootloader_mmap(uint32_t address, uint32_t size) {
    if (!Flash::lies_within(address, size)) {
        return nullptr;
    }
    const auto bytes = unit->flash.read(address, size);
    const std::size_t number = unit->mapped_reads++;
    const std::size_t first = unit->misread.value_or(number + 1);
    if (number < first || number >= first + unit->most_misreads || bytes.empty()) {
        return bytes.data();
    }
    static std::vector<std::uint8_t> wrong;
    wrong.assign(bytes.begin(), bytes.end());
    wrong[unit->is_front_misread ? 0 : wrong.size() / 2] ^= 1U;
    return wrong.data();
}
void bootloader_munmap(const void*) {}
uint32_t bootloader_mmap_get_free_pages() {
    return 128;
}

// The last steps of the bootloader

esp_err_t load_image_on_pc(const esp_partition_pos_t* place, esp_image_metadata_t* facts) {
    loaded_from = place->offset;
    return esp_image_verify(ESP_IMAGE_VERIFY, place,
                            facts);  // the bootloader also looks whether it would overwrite itself
}
void bootloader_random_disable() {
    throw Started{loaded_from};
}
void esp_rom_software_reset_system() {
    throw NothingToStart{};
}
void bootloader_console_deinit() {}
void bootloader_ana_clock_glitch_reset_config(bool) {}
void cache_hal_disable(int, int) {}
void cache_hal_enable(int, int) {}
void mmu_hal_unmap_all() {}
void mmu_hal_map_region() {}
void esp_rom_delay_us(uint32_t) {}
int esp_rom_get_reset_reason(int) {
    return 1;
}

// Checksums

bootloader_sha256_handle_t bootloader_sha256_start() {
    return new ot3::update::Sha256;
}
void bootloader_sha256_data(bootloader_sha256_handle_t handle, const void* data, size_t size) {
    static_cast<ot3::update::Sha256*>(handle)->add({static_cast<const std::uint8_t*>(data), size});
}
void bootloader_sha256_finish(bootloader_sha256_handle_t handle, uint8_t* digest) {
    const std::unique_ptr<ot3::update::Sha256> sha(static_cast<ot3::update::Sha256*>(handle));
    if (digest != nullptr) {
        std::ranges::copy(sha->finish(), digest);
    }
}
uint32_t esp_rom_crc32_le(uint32_t crc, const uint8_t* bytes, uint32_t size) {
    crc = ~crc;
    for (uint32_t i = 0; i < size; ++i) {
        crc ^= bytes[i];
        for (int bit = 0; bit < 8; ++bit) {
            crc = (crc >> 1U) ^ ((crc & 1U) != 0 ? 0xEDB88320U : 0U);
        }
    }
    return ~crc;
}

// Chip

uint32_t efuse_hal_chip_revision() {
    return unit->chip_revision;
}
uint32_t efuse_hal_blk_version() {
    return unit->block_revision;
}
bool efuse_hal_get_disable_wafer_version_major() {
    return false;
}
bool efuse_hal_get_disable_blk_version_major() {
    return false;
}
bool esp_flash_encryption_enabled() {
    return false;
}
esp_err_t esp_flash_set_dangerous_write_protection(esp_flash_t*, bool) {
    return ESP_OK;
}
void esp_restart() {
    throw Restart{};
}

// Partitions

const esp_partition_t* esp_partition_find_first(esp_partition_type_t type, esp_partition_subtype_t subtype,
                                                const char*) {
    const auto found =
        std::ranges::find_if(partitions, [&](const auto& entry) { return is_like(entry, type, subtype); });
    return found == partitions.end() ? nullptr : &*found;
}
esp_partition_iterator_t esp_partition_find(esp_partition_type_t, esp_partition_subtype_t, const char*) {
    return reinterpret_cast<esp_partition_iterator_t>(
        partitions.data());  // only used to look for the running slot, the first entry
}
const esp_partition_t* esp_partition_get(esp_partition_iterator_t iterator) {
    return reinterpret_cast<const esp_partition_t*>(iterator);
}
esp_partition_iterator_t esp_partition_next(esp_partition_iterator_t) {
    return nullptr;
}
void esp_partition_iterator_release(esp_partition_iterator_t) {}
const esp_partition_t* esp_partition_verify(const esp_partition_t* partition) {
    return partition;
}
size_t spi_flash_cache2phys(const void*) {
    return partitions[0].address;
}

esp_err_t esp_partition_read(const esp_partition_t* partition, size_t offset, void* target, size_t size) {
    return lies_within(*partition, offset, size)
               ? bootloader_flash_read(partition->address + offset, target, size, false)
               : ESP_ERR_INVALID_SIZE;
}
esp_err_t esp_partition_write(const esp_partition_t* partition, size_t offset, const void* source, size_t size) {
    return lies_within(*partition, offset, size)
               ? result(
                     unit->flash.write(partition->address + offset, {static_cast<const std::uint8_t*>(source), size}))
               : ESP_ERR_INVALID_SIZE;
}
esp_err_t esp_partition_erase_range(const esp_partition_t* partition, size_t offset, size_t size) {
    return lies_within(*partition, offset, size) ? result(unit->flash.erase(partition->address + offset, size))
                                                 : ESP_ERR_INVALID_SIZE;
}
esp_err_t esp_partition_mmap(const esp_partition_t* partition, size_t offset, size_t size, esp_partition_mmap_memory_t,
                             const void** target, esp_partition_mmap_handle_t* handle) {
    *target = bootloader_mmap(static_cast<uint32_t>(partition->address + offset), static_cast<uint32_t>(size));
    *handle = 1;
    return ESP_OK;
}
void esp_partition_munmap(esp_partition_mmap_handle_t) {}

// Never called: there is no bootloader or table to update, and the test hands the table over itself.

esp_err_t esp_partition_copy(const esp_partition_t*, uint32_t, const esp_partition_t*, uint32_t, size_t) {
    return ESP_FAIL;
}
esp_err_t esp_partition_table_verify(const esp_partition_info_t*, bool, int*) {
    return ESP_FAIL;
}

}  // extern "C"
