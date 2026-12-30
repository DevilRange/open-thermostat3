#pragma once

#include <string_view>

#include "ot3/board/console_port.h"

namespace ot3::app {

/// One line on the serial console.
inline void say(std::string_view text) {
    board::ConsolePort::write(text);
    board::ConsolePort::write("\n");
}

inline void say(std::string_view text, std::string_view more) {
    board::ConsolePort::write(text);
    say(more);
}

}  // namespace ot3::app
