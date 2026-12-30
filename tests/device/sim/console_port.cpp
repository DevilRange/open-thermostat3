// The serial console of the simulated unit: the test types, and reads what the unit answers.
#include "ot3/board/console_port.h"

#include <algorithm>
#include <string>

#include "ot3/board/time.h"
#include "sim/board.h"

namespace ot3::board {

bool ConsolePort::start() {
    return !sim::Board::current().console().waits_for_typing;
}

std::size_t ConsolePort::read(std::span<char> target) {
    if (const std::uint32_t takes_ms = sim::Board::current().console().read_takes_ms; takes_ms > 0) {
        wait_ms(takes_ms);
    }
    std::string& typed = sim::Board::current().console().typed;
    while (sim::Board::current().console().waits_for_typing && typed.empty()) {
        wait_ms(1);
    }
    const std::size_t length = std::min(typed.size(), target.size());
    std::copy_n(typed.begin(), length, target.begin());
    typed.erase(0, length);
    return length;
}

void ConsolePort::write(std::string_view text) {
    sim::Board::current().console().shown += text;
}

std::uint32_t ConsolePort::log_lines() {
    return sim::Board::current().console().log_lines;
}

}  // namespace ot3::board
