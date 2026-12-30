// Draws what the unit shows. Counterpart of firmware/debug_emulator.sh.
// Usage: device_picture MILLISECONDS FILE [MS:X:Y ...] [room=21.4] [boiler=recorded | boiler=0=000a,25=2900]
//   MS:X:Y  touches the glass for 400 ms
//   room    connects the sensor of the unit, which measures this temperature
//   boiler  connects STM32 and boiler, as OT3_BOILER does there: the values of the recordings, with other ones
//   (ID=hexadecimal data)
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <optional>
#include <span>
#include <sstream>
#include <string>
#include <vector>

#include "scenarios.h"

namespace {

struct Wishes {
    std::vector<ot3::sim::Finger> fingers;
    std::optional<float> room_c;
    std::optional<std::string> boiler;
};

bool take(const std::string& text, Wishes& wishes) {
    constexpr double kTapMs = 400;
    const std::size_t value_at = text.find('=') + 1;
    if (text.starts_with("room=")) {
        wishes.room_c = std::strtof(text.substr(value_at).c_str(), nullptr);
        return true;
    }
    if (text.starts_with("boiler=")) {
        wishes.boiler = text.substr(value_at);
        return true;
    }
    unsigned from_ms = 0;
    ot3::sim::Finger finger;
    if (std::sscanf(text.c_str(), "%u:%hu:%hu", &from_ms, &finger.x, &finger.y) != 3) {
        return false;
    }
    finger.from_ms = from_ms;
    finger.to_ms = from_ms + kTapMs;
    wishes.fingers.push_back(finger);
    return true;
}

void connect_boiler(ot3::sim::Board& board, const std::string& values) {
    std::istringstream entries(values);
    for (std::string entry; std::getline(entries, entry, ',');) {
        unsigned id = 0;
        unsigned data = 0;
        if (std::sscanf(entry.c_str(), "%u=%x", &id, &data) == 2) {
            board.set_boiler_value(static_cast<std::uint8_t>(id), static_cast<std::uint16_t>(data));
        }
    }
}

void connect(ot3::sim::Board& board, const Wishes& wishes) {
    constexpr std::uint8_t kGt911Address = 0x5D;
    if (wishes.boiler.has_value()) {
        connect_boiler(board, *wishes.boiler);
    } else {
        board.disconnect_stm32();
    }
    if (wishes.room_c.has_value()) {
        board.connect_aht20(wishes.room_c);
    }
    if (!wishes.fingers.empty()) {
        board.connect_gt911(kGt911Address, wishes.fingers);
    }
}

}  // namespace

int main(int argc, char** argv) {
    const std::span<char*> arguments(argv, static_cast<std::size_t>(argc));
    if (arguments.size() < 3) {
        std::cerr
            << "usage: device_picture MILLISECONDS FILE [MS:X:Y ...] [room=C] [boiler=recorded | boiler=ID=DATA,...]\n";
        return 2;
    }
    Wishes wishes;
    for (const char* text : arguments.subspan(3)) {
        if (!take(text, wishes)) {
            std::cerr << "not understood: " << text << '\n';
            return 2;
        }
    }
    const auto end_ms = static_cast<std::uint32_t>(std::strtoul(arguments[1], nullptr, 10));
    const ot3::sim::Bytes picture =
        ot3::device_test::picture_of_application([&](ot3::sim::Board& board) { connect(board, wishes); }, end_ms);
    std::ofstream file(arguments[2], std::ios::binary);
    file.write(reinterpret_cast<const char*>(picture.data()), static_cast<std::streamsize>(picture.size()));
    file.close();
    std::_Exit(file.good() ? 0 : 1);  // the application is not made to end
}
