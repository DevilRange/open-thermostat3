#include "reserved_memory.h"

#include <esp_attr.h>

#include <optional>

#include "nvs_storage.h"

namespace ot3::reserved {

app::TaskMemory<kBoilerStack>& boiler_task() {
    static app::TaskMemory<kBoilerStack> memory;
    return memory;
}

app::TaskMemory<kSmartHomeStack>& smart_home_task() {
    static app::TaskMemory<kSmartHomeStack> memory;
    return memory;
}

std::span<lv_color_t> drawing_buffer() {
    EXT_RAM_BSS_ATTR static std::array<lv_color_t, display::Display::kDrawPixels> pixels;
    return pixels;
}

std::optional<screen::Screen>& pages() {
    EXT_RAM_BSS_ATTR static std::optional<screen::Screen> instance;
    return instance;
}

settings::Settings& settings() {
    EXT_RAM_BSS_ATTR static settings::Settings values;
    return values;
}

std::span<char> storage_text() {
    EXT_RAM_BSS_ATTR static std::array<char, app::NvsStorage::kTextBufferBytes> characters;
    return characters;
}

std::span<std::uint8_t> update_file() {
    EXT_RAM_BSS_ATTR static std::array<std::uint8_t, kUpdateFileBytes> bytes;
    return bytes;
}

// These three are made in a call: this memory starts with zeros, so start values known at build time would be lost.
BurnerMemory& new_burner_memory() {
    EXT_RAM_BSS_ATTR static std::optional<BurnerMemory> memory;
    return memory.emplace();
}

control::BurnerReport& shown_burner_report() {
    EXT_RAM_BSS_ATTR static std::optional<control::BurnerReport> report;
    return report ? *report : report.emplace();
}

screen::View& shown_view() {
    EXT_RAM_BSS_ATTR static std::optional<screen::View> view;
    return view ? *view : view.emplace();
}

app::TrafficLog::Memory& traffic_log() {
    EXT_RAM_BSS_ATTR static app::TrafficLog::Memory memory;
    return memory;
}

app::SchedulePoints& schedule_points() {
    EXT_RAM_BSS_ATTR static app::SchedulePoints points;
    return points;
}

}  // namespace ot3::reserved
