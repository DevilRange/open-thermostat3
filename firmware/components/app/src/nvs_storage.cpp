#include "nvs_storage.h"

#include <esp_err.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>

namespace ot3::app {
namespace {

/// The key with a zero at its end, as NVS wants it. Longer keys do not exist.
class Key {
public:
    explicit Key(std::string_view text) {
        std::ranges::copy(text.substr(0, std::min(text.size(), text_.size() - 1)), text_.begin());
    }
    [[nodiscard]] const char* text() const { return text_.data(); }

private:
    std::array<char, NVS_KEY_NAME_MAX_SIZE> text_{};
};

template <typename Number>
std::optional<std::size_t> copy_if_read(esp_err_t result, Number value, std::span<std::byte> target) {
    if (result != ESP_OK || target.size() < sizeof(value)) {
        return std::nullopt;
    }
    std::memcpy(target.data(), &value, sizeof(value));
    return sizeof(value);
}

/// Zero if the size is wrong, which core/ rules out.
template <typename Number>
Number number_in(std::span<const std::byte> content) {
    Number number{};
    if (content.size() == sizeof(Number)) {
        std::memcpy(&number, content.data(), sizeof(Number));
    }
    return number;
}

std::optional<std::size_t> read_text(nvs_handle_t handle, const char* key, std::span<std::byte> target) {
    std::size_t size = target.size();
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): NVS takes text only as char
    const esp_err_t result = nvs_get_str(handle, key, reinterpret_cast<char*>(target.data()), &size);
    return result == ESP_OK && size > 0 ? std::optional(size - 1) : std::nullopt;
}

}  // namespace

bool NvsStorage::open(const char* name, const char* partition) {
    partition_ = partition;
    is_open_ = nvs_open_from_partition(partition, name, NVS_READWRITE, &handle_) == ESP_OK;
    return is_open_;
}

std::optional<std::size_t> NvsStorage::read(std::string_view key, StoredType type, std::span<std::byte> target) {
    if (!is_open_) {
        return std::nullopt;
    }
    const Key name(key);
    switch (type) {
        case StoredType::U8: {
            std::uint8_t value = 0;
            const esp_err_t result = nvs_get_u8(handle_, name.text(), &value);
            return copy_if_read(result, value, target);
        }
        case StoredType::I32: {
            std::int32_t value = 0;
            const esp_err_t result = nvs_get_i32(handle_, name.text(), &value);
            return copy_if_read(result, value, target);
        }
        case StoredType::U32: {
            std::uint32_t value = 0;
            const esp_err_t result = nvs_get_u32(handle_, name.text(), &value);
            return copy_if_read(result, value, target);
        }
        case StoredType::I64: {
            std::int64_t value = 0;
            const esp_err_t result = nvs_get_i64(handle_, name.text(), &value);
            return copy_if_read(result, value, target);
        }
        case StoredType::Blob: {
            std::size_t size = target.size();
            const esp_err_t result = nvs_get_blob(handle_, name.text(), target.data(), &size);
            return result == ESP_OK ? std::optional(size) : std::nullopt;
        }
        case StoredType::Text:
            return read_text(handle_, name.text(), target);
    }
    return std::nullopt;
}

bool NvsStorage::write(std::string_view key, StoredType type, std::span<const std::byte> content) {
    const Key name(key);
    return is_open_ && set(name.text(), type, content) == ESP_OK && nvs_commit(handle_) == ESP_OK;
}

esp_err_t NvsStorage::set(const char* key, StoredType type, std::span<const std::byte> content) {
    switch (type) {
        case StoredType::U8:
            return nvs_set_u8(handle_, key, number_in<std::uint8_t>(content));
        case StoredType::I32:
            return nvs_set_i32(handle_, key, number_in<std::int32_t>(content));
        case StoredType::U32:
            return nvs_set_u32(handle_, key, number_in<std::uint32_t>(content));
        case StoredType::I64:
            return nvs_set_i64(handle_, key, number_in<std::int64_t>(content));
        case StoredType::Blob:
            return nvs_set_blob(handle_, key, content.data(), content.size());
        case StoredType::Text:
            return set_text(key, content);
    }
    return ESP_ERR_INVALID_ARG;
}

esp_err_t NvsStorage::set_text(const char* key, std::span<const std::byte> content) {
    if (content.size() >= text_buffer_.size()) {
        return ESP_ERR_NVS_VALUE_TOO_LONG;
    }
    std::memcpy(text_buffer_.data(), content.data(), content.size());
    text_buffer_[content.size()] = '\0';
    return nvs_set_str(handle_, key, text_buffer_.data());
}

void NvsStorage::erase(std::string_view key) {
    if (is_open_ && nvs_erase_key(handle_, Key(key).text()) == ESP_OK) {
        static_cast<void>(nvs_commit(handle_));
    }
}

/// When the flash cannot be read, NVS gives up that page and says "not found" for all that stands there
/// (Storage::findItem of ESP-IDF 5.5). Its statistics then fail, and that tells the two apart.
Presence NvsStorage::look_for(std::string_view key) {
    if (!is_open_) {
        return Presence::Unknown;
    }
    const esp_err_t result = nvs_find_key(handle_, Key(key).text(), nullptr);
    if (result == ESP_OK) {
        return Presence::There;
    }
    nvs_stats_t entries{};
    const bool was_read = result == ESP_ERR_NVS_NOT_FOUND && nvs_get_stats(partition_, &entries) == ESP_OK;
    return was_read ? Presence::Missing : Presence::Unknown;
}

// NOLINTNEXTLINE(readability-make-member-function-const): it changes what is stored, as erase() does
bool NvsStorage::erase_all() {
    return is_open_ && nvs_erase_all(handle_) == ESP_OK && nvs_commit(handle_) == ESP_OK;
}

}  // namespace ot3::app
