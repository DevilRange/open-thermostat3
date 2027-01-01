#include "restart_reason.h"

#include <esp_attr.h>
#include <esp_core_dump.h>
#include <esp_log.h>
#include <esp_rom_sys.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <ranges>
#include <span>

namespace ot3::app::restart_reason {
namespace {

constexpr std::size_t kLongestText = 200;  // an assertion names function, file, line and condition
using Text = std::array<char, kLongestText>;

Text& kept_text() {
    EXT_RAM_BSS_ATTR static Text text;
    return text;
}

struct Cause {
    std::string_view name;
    bool leaves_report = false;
    bool has_number = false;  ///< ESP-IDF has one reason for several causes, the ROM tells them apart
};

Cause cause_of(esp_reset_reason_t reason) {
    switch (reason) {
        case ESP_RST_PANIC:
            return {.name = "Crash", .leaves_report = true};
        case ESP_RST_INT_WDT:
        case ESP_RST_TASK_WDT:
            return {.name = "Watchdog", .leaves_report = true};
        case ESP_RST_WDT:
            return {.name = "Watchdog", .has_number = true};
        case ESP_RST_CPU_LOCKUP:
            return {.name = "Crash"};
        case ESP_RST_BROWNOUT:
        case ESP_RST_PWR_GLITCH:
            return {.name = "Supply voltage too low"};
        default:
            return {};
    }
}

/// In hexadecimal, always all digits.
std::array<char, 2 * sizeof(std::uint32_t)> digits_of(std::uint32_t address) {
    constexpr std::string_view kDigits = "0123456789abcdef";
    constexpr std::uint32_t kBase = 16;
    std::array<char, 2 * sizeof(address)> text{};
    for (char& digit : text | std::views::reverse) {
        digit = kDigits.at(address % kBase);
        address /= kBase;
    }
    return text;
}

/// 9 is the guard of a wanted restart, 16 the one that watches light sleep and the boot loader.
void write_number(std::span<char> target) {
    constexpr std::string_view kBefore = "reset reason ";
    constexpr std::size_t kMostDigits = 4;
    std::array<char, kMostDigits> digits{};
    const int number = static_cast<int>(esp_rom_get_reset_reason(0));
    const auto* const last = std::to_chars(digits.begin(), digits.end(), number).ptr;
    auto* const end = std::ranges::copy(kBefore, std::to_address(target.begin())).out;
    *std::copy(digits.cbegin(), last, end) = '\0';
}

/// What the program said when it gave up, or else where it was. False: the report cannot be read. Its checksum comes
/// first, because ESP-IDF's other two functions follow the addresses in it unchecked, and a crash while a report is
/// written leaves half of one.
bool read_report(std::span<char> target) {
    if (esp_core_dump_image_check() != ESP_OK) {
        return false;
    }
    if (esp_core_dump_get_panic_reason(target.data(), target.size()) == ESP_OK) {
        return true;
    }
    esp_core_dump_summary_t report{};
    if (esp_core_dump_get_summary(&report) != ESP_OK) {
        return false;
    }
    const auto task = std::span(report.exc_task) | std::views::take_while([](char letter) { return letter != '\0'; });
    auto end = std::ranges::copy(std::string_view("task "), target.begin()).out;
    end = std::ranges::copy(task, end).out;
    end = std::ranges::copy(std::string_view(" at 0x"), end).out;
    end = std::ranges::copy(digits_of(report.exc_pc), end).out;
    *end = '\0';
    return true;
}

}  // namespace

void read(esp_reset_reason_t reason) {
    constexpr std::string_view kBetween = ": ";
    const Cause cause = cause_of(reason);
    if (cause.name.empty()) {
        return;
    }
    Text& target = kept_text();
    auto* const end = std::ranges::copy(cause.name, target.begin()).out;
    const std::span<char> report(std::ranges::copy(kBetween, end).out, target.end());
    if (cause.has_number) {
        write_number(report);
    } else if (!cause.leaves_report || !read_report(report)) {
        *end = '\0';
    }
    ESP_LOGE("restart", "%s", target.data());
}

control::RestartCause for_control(esp_reset_reason_t reason) {
    switch (reason) {
        case ESP_RST_SW:
            return control::RestartCause::Software;
        case ESP_RST_TASK_WDT:
            return control::RestartCause::TaskWatchdog;
        default:
            return control::RestartCause::Other;
    }
}

std::string_view text() {
    return kept_text().data();
}

}  // namespace ot3::app::restart_reason
