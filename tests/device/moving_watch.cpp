#include "moving_watch.h"

#include <esp_err.h>
#include <nvs.h>

#include <cstdint>
#include <cstring>
#include <sstream>
#include <string_view>

#include "sim/kernel.h"
#include "sim/trace.h"

namespace ot3::test {
namespace {

using sim::Board;

constexpr std::string_view kOwnArea = "nvs1";

struct Place {
    RealArea* area = nullptr;  ///< none: only the simulated entries
    std::string space;         ///< its name in there
};

/// Where a name space of the simulated board is: "nvs1/NAME" in our own area.
Place place_of(const std::string& name) {
    const std::string prefix = std::string(kOwnArea) + "/";
    const bool is_own = name.starts_with(prefix);
    const auto found = real_areas().find(is_own ? "nvs1" : "nvs");
    return found == real_areas().end()
               ? Place{}
               : Place{.area = found->second.get(), .space = is_own ? name.substr(prefix.size()) : name};
}

std::string text_of(const Board::Namespace& entries, const std::string& key) {
    const auto entry = entries.find(key);
    return entry == entries.end() ? "-" : entry->second.type + ot3::sim::hex(entry->second.content);
}

}  // namespace

Areas& real_areas() {
    static Areas areas;
    return areas;
}

void print_areas(std::ostream& out) {
    for (const auto& [name, area] : real_areas()) {
        out << "start\t" << name << '\t' << area->start_error() << '\n';
        for (const FlashChange& change : area->changes()) {
            out << "flash\t" << change.number << '\t' << name << '\t' << change.at << '\t';
            if (change.written.empty()) {
                out << "erase\t" << change.size << '\n';
            } else {
                out << sim::hex(change.written) << '\n';
            }
        }
        out << "bytes\t" << name << '\t' << sim::hex(area->content()) << '\n';
    }
}

Watch& Watch::get() {
    static Watch watch;
    return watch;
}

void Watch::print(std::ostream& out) const {
    for (const std::string& line : lines_) {
        out << "watch\t" << line << '\n';
    }
}

void Watch::note(const std::string& name, const char* function, const std::string& key, const Board::Namespace& before,
                 const Board::Namespace& after) {
    std::ostringstream line;
    line << static_cast<std::int64_t>(sim::Kernel::current().now_ms()) << '\t' << who_ << '\t' << name << '\t'
         << function << '\t' << key << '\t' << text_of(before, key) << '\t' << text_of(after, key);
    lines_.push_back(line.str());
}

namespace {

std::string name_of(nvs_handle_t handle) {
    return Board::current().is_flash_handle(handle) ? Board::current().flash_namespace_name(handle) : "not open";
}

/// Writes into the real bytes first, if there are any. Only what they take reaches the simulated board.
template <typename Write>
esp_err_t write_both(nvs_handle_t handle, char type, const char* key, const void* content, std::size_t size,
                     Write write) {
    if (Board::current().is_flash_handle(handle)) {
        const Place place = place_of(name_of(handle));
        const int error = place.area == nullptr ? 0 : place.area->write(place.space, type, key, content, size);
        if (error != ESP_OK) {
            return error;
        }
    }
    return write();
}

template <typename Erase>
esp_err_t erase_both(nvs_handle_t handle, const char* key, Erase erase) {
    if (Board::current().is_flash_handle(handle)) {
        const Place place = place_of(name_of(handle));
        const int error = place.area == nullptr ? 0
                          : key == nullptr      ? place.area->erase_all(place.space)
                                                : place.area->erase(place.space, key);
        if (error != ESP_OK) {
            return error;
        }
    }
    return erase();
}

const void* bytes_of(const char* text) {
    return text;
}
template <typename Number>
const void* bytes_of(const Number& number) {
    return &number;
}
std::size_t size_of(const char* text) {
    return std::strlen(text) + 1;
}
template <typename Number>
std::size_t size_of(const Number& /*number*/) {
    return sizeof(Number);
}

/// Does `write` and notes what it does to the keys of this namespace. `key` is noted even if nothing changes.
template <typename Write>
esp_err_t see(const std::string& name, const char* function, const char* key, Write write) {
    const Board::Namespace before = Board::current().flash_namespace(name);
    const esp_err_t result = write();
    const Board::Namespace& after = Board::current().flash_namespace(name);
    if (key != nullptr) {
        Watch::get().note(name, function, key, before, after);
        return result;
    }
    for (const auto& [old_key, entry] : before) {
        Watch::get().note(name, function, old_key, before, after);
    }
    return result;
}

}  // namespace

// The linker leads every call of these functions here first (--wrap, CMakeLists.txt).
extern "C" {

#define OT3_WATCHED(function, type, letter)                                           \
    esp_err_t __real_##function(nvs_handle_t handle, const char* key, type value);    \
    esp_err_t __wrap_##function(nvs_handle_t handle, const char* key, type value) {   \
        return see(name_of(handle), #function, key, [&] {                             \
            return write_both(handle, letter, key, bytes_of(value), size_of(value),   \
                              [&] { return __real_##function(handle, key, value); }); \
        });                                                                           \
    }
OT3_WATCHED(nvs_set_u8, std::uint8_t, 'b')
OT3_WATCHED(nvs_set_i32, std::int32_t, 'i')
OT3_WATCHED(nvs_set_u32, std::uint32_t, 'u')
OT3_WATCHED(nvs_set_i64, std::int64_t, 'l')
OT3_WATCHED(nvs_set_str, const char*, 's')
#undef OT3_WATCHED

esp_err_t __real_nvs_set_blob(nvs_handle_t handle, const char* key, const void* value, std::size_t size);
esp_err_t __wrap_nvs_set_blob(nvs_handle_t handle, const char* key, const void* value, std::size_t size) {
    return see(name_of(handle), "nvs_set_blob", key, [&] {
        return write_both(handle, 'x', key, value, size, [&] { return __real_nvs_set_blob(handle, key, value, size); });
    });
}
esp_err_t __real_nvs_erase_key(nvs_handle_t handle, const char* key);
esp_err_t __wrap_nvs_erase_key(nvs_handle_t handle, const char* key) {
    return see(name_of(handle), "nvs_erase_key", key,
               [&] { return erase_both(handle, key, [&] { return __real_nvs_erase_key(handle, key); }); });
}
esp_err_t __real_nvs_erase_all(nvs_handle_t handle);
esp_err_t __wrap_nvs_erase_all(nvs_handle_t handle) {
    return see(name_of(handle), "nvs_erase_all", nullptr,
               [&] { return erase_both(handle, nullptr, [&] { return __real_nvs_erase_all(handle); }); });
}
esp_err_t __real_nvs_open_from_partition(const char* partition, const char* name, nvs_open_mode_t mode,
                                         nvs_handle_t* handle);
esp_err_t __wrap_nvs_open_from_partition(const char* partition, const char* name, nvs_open_mode_t mode,
                                         nvs_handle_t* handle) {
    // A new name needs room for one entry.
    const Place place = place_of(partition == kOwnArea ? std::string(partition) + "/" + name : name);
    const int error = place.area == nullptr ? 0 : place.area->open(place.space);
    return error != ESP_OK ? error : __real_nvs_open_from_partition(partition, name, mode, handle);
}
esp_err_t __real_nvs_flash_erase();
esp_err_t __wrap_nvs_flash_erase() {
    // One line even if nothing was stored: this must never happen.
    return see("ot-thermostat", "nvs_flash_erase", "*", [] { return __real_nvs_flash_erase(); });
}
}

}  // namespace ot3::test
