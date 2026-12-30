#include "ot3/board/console_port.h"

#include <esp_log.h>
#include <fcntl.h>
#include <unistd.h>

#include <atomic>
#include <cerrno>
#include <cstdarg>
#include <cstdio>

namespace ot3::board {
namespace {

std::atomic<std::uint32_t>& line_count() {
    static std::atomic<std::uint32_t> count = 0;
    return count;
}

/// Every task that logs runs through here, so it only counts. `errno` stays: ESP-IDF's web server writes a line before
/// it looks why nothing has come, and without a console the write itself fails.
[[gnu::format(printf, 1, 0)]] int write_log_line(const char* format, std::va_list values) {
    const int reason = errno;
    const int length = std::vprintf(format, values);
    errno = reason;
    line_count().fetch_add(1, std::memory_order_relaxed);
    return length;
}

}  // namespace

bool ConsolePort::start() {
    esp_log_set_vprintf(&write_log_line);
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg): the system has no other function for it
    return ::fcntl(STDIN_FILENO, F_SETFL, O_NONBLOCK) == 0;
}

std::size_t ConsolePort::read(std::span<char> target) {
    const auto length = ::read(STDIN_FILENO, target.data(), target.size());
    return length > 0 ? static_cast<std::size_t>(length) : 0;
}

void ConsolePort::write(std::string_view text) {
    static_cast<void>(std::fwrite(text.data(), 1, text.size(), stdout));
    static_cast<void>(std::fflush(stdout));
}

std::uint32_t ConsolePort::log_lines() {
    return line_count().load(std::memory_order_relaxed);
}

}  // namespace ot3::board
