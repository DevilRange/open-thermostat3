// Simulated NVS of ESP-IDF: namespaces in the memory of the board. Only writing is recorded, as in the vectors.
#include <esp_partition.h>
#include <nvs.h>
#include <nvs_flash.h>

#include <cstring>
#include <string>

#include "sim/board.h"
#include "sim/kernel.h"

using ot3::sim::Board;
using ot3::sim::Bytes;
using ot3::sim::FlashEntry;
using ot3::sim::FlashFault;
using ot3::sim::Kernel;

namespace {

Board::Namespace& entries(nvs_handle_t handle) {
    return Board::current().flash_namespace(handle);
}

/// `fault` means the partition of the original.
bool fails(nvs_handle_t handle, FlashFault fault) {
    const bool is_own_area = Board::current().flash_namespace_name(handle).starts_with("nvs1/");
    return Board::current().flash_fails(is_own_area ? FlashFault::OwnArea : fault);
}

esp_err_t fault_of_writing(nvs_handle_t handle) {
    if (!Board::current().is_flash_handle(handle)) {
        return ESP_ERR_NVS_INVALID_HANDLE;
    }
    return fails(handle, FlashFault::Write) ? ESP_ERR_NVS_NOT_ENOUGH_SPACE : ESP_OK;
}

const FlashEntry* find(nvs_handle_t handle, const char* key, char type) {
    if (!Board::current().is_flash_handle(handle) || fails(handle, FlashFault::Read)) {
        return nullptr;
    }
    const auto found = entries(handle).find(key);
    return found != entries(handle).end() && found->second.type == type ? &found->second : nullptr;
}

template <typename Number>
esp_err_t get_number(nvs_handle_t handle, const char* key, char type, Number* value) {
    const FlashEntry* entry = find(handle, key, type);
    if (entry == nullptr) {
        return ESP_ERR_NVS_NOT_FOUND;
    }
    std::memcpy(value, entry->content.data(), sizeof(Number));
    return ESP_OK;
}

template <typename Number>
esp_err_t set_number(nvs_handle_t handle, const char* call, const char* key, char type, Number value) {
    if (const esp_err_t fault = fault_of_writing(handle); fault != ESP_OK) {
        return fault;
    }
    Kernel::current().record(call, {{"key", std::string(key)}, {"value", static_cast<long long>(value)}});
    Bytes content(sizeof(Number));
    std::memcpy(content.data(), &value, sizeof(Number));
    entries(handle)[key] = {.type = type, .content = content};
    return ESP_OK;
}

/// Texts and blobs. Without a target only the size is told, as NVS does it.
esp_err_t get_bytes(nvs_handle_t handle, const char* key, char type, void* value, std::size_t* size) {
    const FlashEntry* entry = find(handle, key, type);
    if (entry == nullptr) {
        return ESP_ERR_NVS_NOT_FOUND;
    }
    const bool fits = value == nullptr || *size >= entry->content.size();
    *size = entry->content.size();
    if (value != nullptr && fits) {
        std::memcpy(value, entry->content.data(), entry->content.size());
    }
    return fits ? ESP_OK : ESP_ERR_NVS_INVALID_LENGTH;
}

}  // namespace

esp_err_t nvs_flash_init() {
    Kernel::current().record("nvs_flash_init");
    return Board::current().flash_fails(FlashFault::Init) ? ESP_FAIL : ESP_OK;
}

esp_err_t nvs_flash_erase() {
    Kernel::current().record("nvs_flash_erase");
    Board::current().erase_flash_storage();
    return ESP_OK;
}

const esp_partition_t* esp_partition_find_first(esp_partition_type_t /*type*/, esp_partition_subtype_t /*subtype*/,
                                                const char* label) {
    static const esp_partition_t own_area{.size = 256 * 1024, .label = "nvs1"};
    const bool is_there =
        own_area.label == std::string(label) && !Board::current().flash_fails(FlashFault::OwnAreaMissing);
    return is_there ? &own_area : nullptr;
}

esp_err_t nvs_flash_init_partition_ptr(const esp_partition_t* /*partition*/) {
    if (Board::current().flash_fails(FlashFault::OwnAreaUnusable)) {
        return ESP_ERR_NVS_NO_FREE_PAGES;
    }
    return Board::current().flash_fails(FlashFault::OwnArea) ? ESP_FAIL : ESP_OK;
}

esp_err_t nvs_flash_erase_partition_ptr(const esp_partition_t* /*partition*/) {
    Board::current().erase_own_area();
    return ESP_OK;
}

esp_err_t nvs_open(const char* name, nvs_open_mode_t mode, nvs_handle_t* handle) {
    return nvs_open_from_partition(NVS_DEFAULT_PART_NAME, name, mode, handle);
}

esp_err_t nvs_open_from_partition(const char* partition, const char* name, nvs_open_mode_t /*mode*/,
                                  nvs_handle_t* handle) {
    const bool is_own_area = std::string(partition) != NVS_DEFAULT_PART_NAME;
    if (Board::current().flash_fails(is_own_area ? FlashFault::OwnArea : FlashFault::Open)) {
        return ESP_ERR_NVS_NOT_ENOUGH_SPACE;
    }
    *handle = Board::current().open_flash_namespace(is_own_area ? std::string(partition) + "/" + name : name);
    return ESP_OK;
}

/// As in ESP-IDF, what cannot be read is "not found" too: only nvs_get_stats() tells it apart
/// (tests/update/cases/installer_notes_test.cpp shows that with the library itself).
esp_err_t nvs_find_key(nvs_handle_t handle, const char* key, nvs_type_t* /*type*/) {
    if (!Board::current().is_flash_handle(handle)) {
        return ESP_ERR_NVS_INVALID_HANDLE;
    }
    const bool is_there = !fails(handle, FlashFault::Read) && entries(handle).contains(key);
    return is_there ? ESP_OK : ESP_ERR_NVS_NOT_FOUND;
}

esp_err_t nvs_get_u8(nvs_handle_t handle, const char* key, std::uint8_t* value) {
    return get_number(handle, key, 'b', value);
}
esp_err_t nvs_get_i32(nvs_handle_t handle, const char* key, std::int32_t* value) {
    return get_number(handle, key, 'i', value);
}
esp_err_t nvs_get_u32(nvs_handle_t handle, const char* key, std::uint32_t* value) {
    return get_number(handle, key, 'u', value);
}
esp_err_t nvs_get_i64(nvs_handle_t handle, const char* key, std::int64_t* value) {
    return get_number(handle, key, 'l', value);
}
esp_err_t nvs_get_str(nvs_handle_t handle, const char* key, char* value, std::size_t* size) {
    return get_bytes(handle, key, 's', value, size);
}
esp_err_t nvs_get_blob(nvs_handle_t handle, const char* key, void* value, std::size_t* size) {
    return get_bytes(handle, key, 'x', value, size);
}

esp_err_t nvs_set_u8(nvs_handle_t handle, const char* key, std::uint8_t value) {
    return set_number(handle, "nvs_set_u8", key, 'b', value);
}
esp_err_t nvs_set_i32(nvs_handle_t handle, const char* key, std::int32_t value) {
    return set_number(handle, "nvs_set_i32", key, 'i', value);
}
esp_err_t nvs_set_u32(nvs_handle_t handle, const char* key, std::uint32_t value) {
    return set_number(handle, "nvs_set_u32", key, 'u', value);
}
esp_err_t nvs_set_i64(nvs_handle_t handle, const char* key, std::int64_t value) {
    return set_number(handle, "nvs_set_i64", key, 'l', value);
}

esp_err_t nvs_set_str(nvs_handle_t handle, const char* key, const char* value) {
    if (const esp_err_t fault = fault_of_writing(handle); fault != ESP_OK) {
        return fault;
    }
    if (fails(handle, FlashFault::WriteText)) {
        return ESP_ERR_NVS_NOT_ENOUGH_SPACE;
    }
    constexpr std::size_t kMostBytes = 4000;  // with the zero
    const std::string text(value);
    if (text.size() >= kMostBytes) {
        return ESP_ERR_NVS_VALUE_TOO_LONG;
    }
    Kernel::current().record("nvs_set_str", {{"key", std::string(key)}, {"value", text}});
    Bytes content(text.begin(), text.end());
    content.push_back(0);
    entries(handle)[key] = {.type = 's', .content = content};
    return ESP_OK;
}

esp_err_t nvs_set_blob(nvs_handle_t handle, const char* key, const void* value, std::size_t size) {
    if (const esp_err_t fault = fault_of_writing(handle); fault != ESP_OK) {
        return fault;
    }
    const auto* bytes = static_cast<const std::uint8_t*>(value);
    const Bytes content(bytes, bytes + size);
    Kernel::current().record("nvs_set_blob", {{"key", std::string(key)}, {"value", ot3::sim::hex(content)}});
    entries(handle)[key] = {.type = 'x', .content = content};
    return ESP_OK;
}

esp_err_t nvs_erase_key(nvs_handle_t handle, const char* key) {
    if (const esp_err_t fault = fault_of_writing(handle); fault != ESP_OK) {
        return fault;
    }
    if (entries(handle).erase(key) == 0) {
        return ESP_ERR_NVS_NOT_FOUND;
    }
    Kernel::current().record("nvs_erase_key", {{"key", std::string(key)}});
    return ESP_OK;
}

esp_err_t nvs_erase_all(nvs_handle_t handle) {
    if (const esp_err_t fault = fault_of_writing(handle); fault != ESP_OK) {
        return fault;
    }
    entries(handle).clear();
    Kernel::current().record("nvs_erase_all", {{"namespace", Board::current().flash_namespace_name(handle)}});
    return ESP_OK;
}

/// Invented numbers.
esp_err_t nvs_get_stats(const char* partition, nvs_stats_t* target) {
    const bool is_own_area = std::string(partition) == "nvs1";
    if (Board::current().flash_fails(is_own_area ? FlashFault::OwnArea : FlashFault::Read)) {
        return ESP_ERR_INVALID_STATE;
    }
    constexpr std::size_t kTotal = 504;
    const std::size_t used = is_own_area ? 3 : 217;
    *target = {
        .used_entries = used,
        .free_entries = kTotal - used,
        .available_entries = kTotal - used - 126,
        .total_entries = kTotal,
        .namespace_count = 1,
    };
    return ESP_OK;
}

esp_err_t nvs_commit(nvs_handle_t handle) {
    if (const esp_err_t fault = fault_of_writing(handle); fault != ESP_OK) {
        return fault;
    }
    Kernel::current().record("nvs_commit", {{"namespace", Board::current().flash_namespace_name(handle)}});
    return ESP_OK;
}
