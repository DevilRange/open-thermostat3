#pragma once

#include <lvgl.h>

#include <array>
#include <cstdint>
#include <optional>
#include <span>

#include "ot3/burner_diary.h"
#include "ot3/burner_report.h"
#include "ot3/display/display.h"
#include "ot3/screen/screen.h"
#include "ot3/settings.h"
#include "screen_schedule.h"
#include "task.h"
#include "traffic_log.h"

/// The stacks, queues and buffers that the application needs for ever. They are fixed at build time, so that a unit
/// that has started has them for ever. firmware/size_report.py adds up what stands in this namespace. Stack sizes:
/// specs/05a, section 4.
namespace ot3::reserved {

inline constexpr std::size_t kBoilerStack = 3072;
inline constexpr std::size_t kSmartHomeStack = 5248;

/// A slot of the partition table, so the longest program.
inline constexpr std::size_t kUpdateFileBytes = 0x3D0000;

// The tasks that run for ever. The others take their stacks from the heap (app::start_short_task).
[[nodiscard]] app::TaskMemory<kBoilerStack>& boiler_task();
[[nodiscard]] app::TaskMemory<kSmartHomeStack>& smart_home_task();

// In PSRAM: the drawing buffer as in the original (specs/05c, section 5), the pages of the screen, and 29 KB that are
// used rarely; 3.8 MB for the file of an update (F08). PSRAM starts as zeros. Only tasks use it, and none of them runs
// while the flash is written and the cache is off.
[[nodiscard]] std::span<lv_color_t> drawing_buffer();
[[nodiscard]] std::optional<screen::Screen>& pages();
[[nodiscard]] settings::Settings& settings();
[[nodiscard]] std::span<char> storage_text();
[[nodiscard]] app::TrafficLog::Memory& traffic_log();
[[nodiscard]] app::SchedulePoints& schedule_points();
[[nodiscard]] std::span<std::uint8_t> update_file();

/// What burner protection (F05) tells of itself. The control works without it.
struct BurnerMemory {
    control::BurnerDiary diary;    // belongs to the OpenTherm task
    control::BurnerReport report;  // its copy for the others, under a lock
};
/// As new after every call.
[[nodiscard]] BurnerMemory& new_burner_memory();
/// The main loop's own copy of the report.
[[nodiscard]] control::BurnerReport& shown_burner_report();
/// What the screen shows. Not on the stack of `main`, which is at its deepest while LVGL draws this.
[[nodiscard]] screen::View& shown_view();

}  // namespace ot3::reserved
