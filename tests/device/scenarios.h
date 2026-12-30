#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "sim/board.h"

namespace ot3::device_test {

using Prepare = std::function<void(sim::Board&)>;

struct Scenario {
    Prepare prepare;
    void (*program)();  ///< app_main(), or a part of the application
};

/// The scenarios of specs/vectors/05e-*.json that can be run so far, with the same names.
[[nodiscard]] const std::map<std::string, Scenario>& scenarios();

/// Runs the device application on hardware that `prepare` has connected and returns its trace, one line per call. It
/// runs in a process of its own, because it is meant to be started once: LVGL and the application live for ever.
/// Throws if it crashes.
[[nodiscard]] std::vector<std::string> run(const Scenario& scenario, std::uint32_t end_ms);
[[nodiscard]] std::vector<std::string> run_application(const Prepare& prepare, std::uint32_t end_ms);

/// The picture on the panel at that time, see Board::picture(). Runs in this process, which has to end with _Exit()
/// afterwards.
[[nodiscard]] sim::Bytes picture_of_application(const Prepare& prepare, std::uint32_t end_ms);

/// Only the link to the STM32: after 11 s a task `httpd` installs a program of 1,000 bytes.
void update_stm32();
/// The content of that program.
[[nodiscard]] std::vector<std::uint8_t> stm32_program();

}  // namespace ot3::device_test
