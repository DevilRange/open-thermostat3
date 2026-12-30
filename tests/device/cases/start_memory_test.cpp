// What happens if there is no memory for one of the three tasks that are needed only at the start.
#include <doctest/doctest.h>
#include <sys/wait.h>
#include <unistd.h>

#include <array>
#include <csignal>
#include <cstdio>
#include <functional>
#include <stdexcept>
#include <string>

#include "cases/trace_lines.h"
#include "scenarios.h"

namespace {

using ot3::device_test::count;
using ot3::device_test::Lines;
using ot3::device_test::run_application;
using ot3::sim::Board;

/// The log of a unit that ends with abort(), which on the device is a restart, and with which signal it ended.
struct Crash {
    std::string log;
    int signal = 0;
};

/// run_application() has a process of its own for the unit. This one is only there to catch the log.
Crash crash_of(const std::function<void()>& unit) {
    std::array<int, 2> ends{};
    REQUIRE(pipe(ends.data()) == 0);
    REQUIRE(std::fflush(stdout) == 0);
    const pid_t child = fork();
    REQUIRE(child >= 0);
    if (child == 0) {
        dup2(ends[1], STDOUT_FILENO);
        std::setvbuf(stdout, nullptr, _IONBF, 0);
        std::signal(SIGABRT, SIG_DFL);  // doctest has its own, which ends the process in another way
        try {
            unit();
        } catch (const std::runtime_error& crash) {
            const std::string text = crash.what();
            constexpr int kSignalBits = 0x7F;
            _exit(std::stoi(text.substr(text.rfind(' '))) & kSignalBits);
        }
        _exit(0);
    }
    close(ends[1]);
    Crash crash;
    std::array<char, 4096> part{};
    for (ssize_t length = 0; (length = read(ends[0], part.data(), part.size())) > 0;) {
        crash.log.append(part.data(), static_cast<std::size_t>(length));
    }
    close(ends[0]);
    int status = 0;
    REQUIRE(waitpid(child, &status, 0) == child);
    REQUIRE(WIFEXITED(status));
    crash.signal = WEXITSTATUS(status);
    return crash;
}

Lines run_without_memory_for(const std::string& task, bool is_new_version = false) {
    return run_application(
        [&](Board& board) {
            if (is_new_version) {
                board.set_new_version();
            }
            board.connect_aht20();
            board.refuse_task(task);
        },
        20'000);
}

}  // namespace

TEST_CASE("without memory for the task that starts the display the unit heats all the same") {
    const Lines trace = run_without_memory_for("Display Setup");
    const long words = count(trace, R"("uart": 1, "data": "a00004)");
    CHECK(words >= 39);
    CHECK(words <= 40);
    CHECK(count(trace, "panel_command") == 0);
    CHECK(count(trace, "esp_restart") == 0);
}

TEST_CASE("without memory for the task of the interrupts or of the boiler link the unit says so and starts again") {
    for (const char* const task : {"gpio-isr-init", "OT Init"}) {
        CAPTURE(task);
        const auto [log, signal] = crash_of([&] { static_cast<void>(run_without_memory_for(task)); });
        CHECK(signal == SIGABRT);
        CHECK(log.find("E fatal: ") != std::string::npos);
        CHECK(log.find("application.cpp") != std::string::npos);
        CHECK(log.find("NO_MEM") != std::string::npos);
    }
}

TEST_CASE("a hanging set-up of the interrupts, which comes before the watchdog, ends in a restart too") {
    const auto [log, signal] = crash_of(
        [] { static_cast<void>(run_application([](Board& board) { board.hang_task("gpio-isr-init"); }, 20'000)); });
    CHECK(signal == SIGABRT);
    CHECK(log.find("E fatal: ") != std::string::npos);
    CHECK(log.find("TIMEOUT") != std::string::npos);
}

TEST_CASE("a version on trial without memory for its watching task crashes, so that the one before returns") {
    const auto [log, signal] = crash_of([] { static_cast<void>(run_without_memory_for("OTA", true)); });
    CHECK(signal == SIGABRT);
    CHECK(log.find("no memory to watch over the trial") != std::string::npos);
    CHECK(count(run_without_memory_for("OTA"), "esp_restart") == 0);  // confirmed long ago: it heats
}
