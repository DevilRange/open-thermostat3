#include "scenarios.h"

#include <sys/wait.h>
#include <unistd.h>

#include <array>
#include <cstdio>
#include <stdexcept>
#include <string_view>
#include <utility>

#include "ot3/app/application.h"
#include "sim/kernel.h"
#include "sim/trace.h"

extern "C" void app_main();

namespace ot3::device_test {
namespace {

constexpr std::uint8_t kGt911Address = 0x5D;

/// Seconds without a touch until the display dims and goes off.
void set_display_times(sim::Board& board, std::uint8_t dim_s, std::uint8_t off_s) {
    auto& settings = board.flash_namespace("ot-thermostat");
    settings["DispDimTout"] = {.type = 'b', .content = {dim_s}};
    settings["DispOffTout"] = {.type = 'b', .content = {off_s}};
}

/// The room temperature comes from the thermometer with this address.
void choose_bluetooth(sim::Board& board, const std::string& address) {
    constexpr std::uint8_t kBluetooth = 2;
    auto& settings = board.flash_namespace("ot-thermostat");
    settings["tempSource"] = {.type = 'i', .content = {kBluetooth, 0, 0, 0}};
    sim::Bytes text(address.begin(), address.end());
    text.push_back(0);
    settings["bleSensorAddr"] = {.type = 's', .content = text};
}

/// In the recording the touch that wakes the display also presses "manual" (B58).
void run_with_waking_touch() {
    app::run_application({.screen = {.waking_touch_presses_nothing = false}});
}

/// In the recordings a room of 0.0 degrees counts until the first reading, and the room filter starts with it (B03).
void run_with_unread_sensor() {
    Deviations room = firmware_deviations();
    room.builtin_needs_reading = false;
    app::run_application({.screen = {}, .room = room});
}

/// Settings, room and boiler of the recordings heat-*: a target of 21.0 in a room of 19.0, PID.
void prepare_cold_room(sim::Board& board, std::string_view mode, std::vector<sim::Finger> fingers) {
    constexpr std::uint8_t kStatus = 0;
    constexpr std::uint8_t kModulation = 17;
    constexpr std::uint8_t kHotWaterTarget = 56;
    board.connect_aht20(19.0F);
    board.connect_gt911(kGt911Address, std::move(fingers));
    board.set_boiler_value(kHotWaterTarget, 0x3200);
    board.set_boiler_value_while_heating(kStatus, 0x000A);
    board.set_boiler_value_while_heating(kModulation, 0x2800);
    auto& settings = board.flash_namespace("ot-thermostat");
    settings["chMode"] = {.type = 's', .content = sim::Bytes(mode.begin(), mode.end())};
    settings["chMode"].content.push_back(0);
    settings["mqttIdTopics"] = {.type = 'b', .content = {1}};
    settings["HeatingAlgo"] = {.type = 'b', .content = {0}};
    settings["roomSp"] = {.type = 'x', .content = {0x00, 0x00, 0xA8, 0x41}};
    settings["pidKp"] = {.type = 'x', .content = {0x00, 0x00, 0xF0, 0x41}};
    settings["pidKi"] = {.type = 'x', .content = {0x0A, 0xD7, 0x23, 0x3C}};
}

[[noreturn]] void run_child(const Scenario& scenario, std::uint32_t end_ms, int output) {
    sim::Trace trace;
    {
        sim::Kernel kernel(trace);
        sim::Board board(kernel);
        scenario.prepare(board);
        kernel.start_main(scenario.program);
        kernel.run_until(end_ms);
    }
    std::FILE* file = fdopen(output, "w");
    for (const std::string& line : trace.lines()) {
        std::fprintf(file, "%s\n", line.c_str());
    }
    std::fclose(file);
    std::_Exit(0);  // the parent's test framework must not run its own end here
}

std::vector<std::string> read_lines(int input) {
    std::string text;
    std::array<char, 65536> buffer{};
    for (ssize_t count = 0; (count = read(input, buffer.data(), buffer.size())) > 0;) {
        text.append(buffer.data(), static_cast<std::size_t>(count));
    }
    std::vector<std::string> lines;
    for (std::size_t start = 0, end = 0; (end = text.find('\n', start)) != std::string::npos; start = end + 1) {
        lines.push_back(text.substr(start, end - start));
    }
    return lines;
}

}  // namespace

const std::map<std::string, Scenario>& scenarios() {
    static const std::map<std::string, Scenario> all{
        {"cold-start",
         {[](sim::Board& board) {
              board.connect_aht20();
              board.connect_gt911(kGt911Address);
          },
          app_main}},
        {"touch-ft6xxx",
         {[](sim::Board& board) {
              board.connect_aht20();
              board.connect_ft6xxx({{.from_ms = 1500, .to_ms = 1700, .x = 240, .y = 240}});
          },
          app_main}},
        {"bluetooth",
         {[](sim::Board& board) {
              board.connect_aht20();
              board.connect_gt911(kGt911Address);
              choose_bluetooth(board, "a4:c1:38:12:34:56");
          },
          app_main}},
        {"touch-missing", {[](sim::Board& board) { board.connect_aht20(); }, app_main}},
        {"sensor-missing", {[](sim::Board& board) { board.connect_gt911(kGt911Address); }, app_main}},
        {"first-start-after-update",
         {[](sim::Board& board) {
              board.connect_aht20();
              board.connect_gt911(kGt911Address);
              board.set_new_version();
          },
          app_main}},
        {"stm32-silent",
         {[](sim::Board& board) {
              board.connect_aht20();
              board.connect_gt911(kGt911Address);
              board.disconnect_stm32();
          },
          app_main}},
        {"screen-off-on",
         {[](sim::Board& board) {
              board.connect_aht20();
              board.connect_gt911(kGt911Address, {{.from_ms = 14'000, .to_ms = 14'600, .x = 240, .y = 400}});
              set_display_times(board, 5, 8);
          },
          run_with_waking_touch}},
        {"normal-minute",
         {[](sim::Board& board) {
              board.connect_aht20();
              board.connect_gt911(kGt911Address);
              set_display_times(board, 5, 10);
          },
          run_with_unread_sensor}},
        {"heat-cold-room", {[](sim::Board& board) { prepare_cold_room(board, "heat", {}); }, run_with_unread_sensor}},
        {"heat-target-by-touch",
         {[](sim::Board& board) {
              prepare_cold_room(board, "off",
                                {{.from_ms = 20'000, .to_ms = 20'200, .x = 172, .y = 386},
                                 {.from_ms = 30'000, .to_ms = 30'200, .x = 278, .y = 440},
                                 {.from_ms = 30'600, .to_ms = 30'800, .x = 278, .y = 440}});
          },
          run_with_unread_sensor}},
        {"stm32-update", {[](sim::Board& board) { board.silence_sensors(); }, update_stm32}},
    };
    return all;
}

std::vector<std::string> run_application(const Prepare& prepare, std::uint32_t end_ms) {
    return run({prepare, app_main}, end_ms);
}

sim::Bytes picture_of_application(const Prepare& prepare, std::uint32_t end_ms) {
    sim::Trace trace;
    sim::Kernel kernel(trace);
    sim::Board board(kernel);
    prepare(board);
    kernel.start_main(app_main);
    kernel.run_until(end_ms);
    return board.picture();
}

std::vector<std::string> run(const Scenario& scenario, std::uint32_t end_ms) {
    std::array<int, 2> ends{};
    if (pipe(ends.data()) != 0) {
        throw std::runtime_error("no pipe");
    }
    std::fflush(nullptr);
    const pid_t child = fork();
    if (child < 0) {
        throw std::runtime_error("no process");
    }
    if (child == 0) {
        close(ends[0]);
        run_child(scenario, end_ms, ends[1]);
    }
    close(ends[1]);
    std::vector<std::string> lines = read_lines(ends[0]);
    close(ends[0]);
    int status = 0;
    waitpid(child, &status, 0);
    if (status != 0) {
        throw std::runtime_error("the application has crashed, status " + std::to_string(status));
    }
    return lines;
}

}  // namespace ot3::device_test
