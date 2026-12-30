#include "console.h"

#include <esp_log.h>

#include <array>
#include <cstddef>
#include <span>
#include <utility>

#include "ot3/board/time.h"
#include "ot3/elapsed.h"

namespace ot3::app {

void Console::start() {
    constexpr std::uint32_t kAfterStartMs = 10'000;
    awake_.create("console-rx");
    keep_awake(board::now_ms(), kAfterStartMs);
    can_read_ = board::ConsolePort::start();
    if (!can_read_) {
        ESP_LOGW("console", "typed text cannot be read");  // the main loop must not wait for it
    }
}

void Console::keep_awake(std::uint32_t now_ms, std::uint32_t for_ms) {
    if (!std::exchange(holds_awake_, true)) {
        awake_.hold();
    }
    awake_since_ms_ = now_ms;
    awake_for_ms_ = for_ms;
}

void Console::pass(std::uint32_t now_ms) {
    constexpr std::uint32_t kAfterCharacterMs = 60'000;
    constexpr std::size_t kMostPerPass = 64;
    const std::uint32_t log_lines = board::ConsolePort::log_lines();
    if (std::exchange(log_lines_, log_lines) != log_lines && editor_.is_typing()) {
        board::ConsolePort::write(editor_.text());  // so that the typed text stands behind the log line once more
    }
    std::array<char, kMostPerPass> typed{};
    const std::size_t count = can_read_ ? board::ConsolePort::read(typed) : 0;
    if (count > 0) {
        keep_awake(now_ms, kAfterCharacterMs);
    } else if (holds_awake_ && has_elapsed(now_ms, awake_since_ms_, awake_for_ms_)) {
        awake_.release();
        holds_awake_ = false;
    }
    for (const char character : std::span(typed).first(count)) {
        take(character);
    }
    commands_.pass();
}

void Console::take(char character) {
    const LineEditor::Step step = editor_.take(character);
    board::ConsolePort::write(step.echo);
    if (step.event == LineEditor::Event::Line) {
        commands_.run(editor_.text());
    } else if (step.event == LineEditor::Event::TooLong) {
        board::ConsolePort::write("The line is too long, nothing was done\n");
    }
}

}  // namespace ot3::app
