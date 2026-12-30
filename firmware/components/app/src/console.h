#pragma once

#include <cstdint>

#include "console_commands.h"
#include "line_editor.h"
#include "ot3/board/awake_lock.h"
#include "ot3/board/console_port.h"

namespace ot3::app {

/// The serial console (specs/05a, section 10). No light sleep while somebody may type: for the first 10 s after the
/// start, and for 60 s after every character.
class Console {
public:
    Console(network::MainLoop& unit, network::Network& network, SettingsPart& settings)
        : commands_(unit, network, settings) {}

    void start();
    /// By the main loop, after the settings have been loaded.
    void pass(std::uint32_t now_ms);

private:
    void take(char character);
    void keep_awake(std::uint32_t now_ms, std::uint32_t for_ms);

    ConsoleCommands commands_;
    LineEditor editor_;
    std::uint32_t log_lines_ = 0;  // seen
    board::AwakeLock awake_;
    std::uint32_t awake_since_ms_ = 0;
    std::uint32_t awake_for_ms_ = 0;
    bool holds_awake_ = false;
    bool can_read_ = false;
};

}  // namespace ot3::app
