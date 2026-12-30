// The flow target of the mode manual and CH max, changed from elsewhere while the whole application runs.
#include <doctest/doctest.h>

#include <cstdint>
#include <string>
#include <vector>

#include "application.h"
#include "cases/trace_lines.h"
#include "ot3/board/time.h"
#include "ot3/settings_config.h"
#include "ot3/settings_requests.h"
#include "reserved_memory.h"
#include "scenarios.h"

namespace {

using ot3::device_test::Lines;
using ot3::settings::Id;
using ot3::settings::Settings;
using ot3::sim::Kernel;

constexpr std::uint8_t kFlowTargetId = 1;
constexpr std::uint8_t kMaxChSetpointId = 57;
constexpr std::uint32_t kChangeMs = 60'000;
constexpr const char* kStoredTarget = R"("stored flow target", "tenths": )";

/// As app_main(), and at kChangeMs a job of the network changes the settings. Every new target in them gets a line.
template <void (*change)(Settings&)>
void run_with_change() {
    static ot3::app::Application app{{}};
    Settings& settings = ot3::reserved::settings();
    app.start();
    bool changed = false;
    float shown_c = 0.0F;
    while (true) {
        if (!changed && ot3::board::now_ms() >= kChangeMs) {
            changed = true;
            change(settings);
        }
        app.pass();
        if (const float stored_c = settings.get<Id::ManualSetpoint>(); stored_c != shown_c) {
            shown_c = stored_c;
            Kernel::current().record("stored flow target", {{"tenths", static_cast<long long>(stored_c * 10.0F)}});
        }
        constexpr std::uint32_t kPauseMs = 50;
        ot3::board::wait_ms(kPauseMs);
    }
}

/// Mode manual with 45 degrees and this CH max, and a boiler that keeps the highest setpoint it is given (ID 57). It
/// reports the old one for up to 200 s, because the link writes and reads it in turns.
Lines trace_of(void (*program)(), std::vector<std::uint8_t> ch_max) {
    const auto prepare = [&](ot3::sim::Board& board) {
        board.connect_aht20();
        board.keep_written_value(kMaxChSetpointId);
        auto& settings = board.flash_namespace("ot-thermostat");
        settings["chMode"] = {.type = 's', .content = {'m', 'a', 'n', 'u', 'a', 'l', 0}};
        settings["manualSetpoint"] = {.type = 'x', .content = {0x00, 0x00, 0x34, 0x42}};  // 45.0
        settings["chLimit"] = {.type = 'x', .content = ch_max};
    };
    return ot3::device_test::run({prepare, program}, kChangeMs + 240'000);
}

const std::vector<std::uint8_t> k45{0x00, 0x00, 0x34, 0x42};

/// The value that was written last.
std::uint32_t last_written(const Lines& trace, std::uint8_t id) {
    constexpr std::uint32_t kWrite = 0x10000000U;
    auto words = ot3::device_test::words_with_id(trace, id);
    std::erase_if(words, [](std::uint32_t word) { return (word & 0x70000000U) != kWrite; });
    REQUIRE_FALSE(words.empty());
    return words.back() & 0xFFFFU;
}

void save_then_target(Settings& settings) {
    static_cast<void>(ot3::settings::save_config(settings, R"({"chMin":0,"chMax":70})", {}));
    settings.set<Id::ManualSetpoint>(65.0F);
}

void restore_both(Settings& settings) {
    static_cast<void>(ot3::settings::restore_backup(settings, R"({"manualSetpoint":65,"chLimit":70})", {}));
}

}  // namespace

TEST_CASE("a flow target that comes together with a higher CH max is kept and reaches the boiler") {
    for (void (*program)() : {run_with_change<save_then_target>, run_with_change<restore_both>}) {
        const Lines trace = trace_of(program, k45);
        CHECK(ot3::device_test::count(trace, kStoredTarget) == 2);
        CHECK(ot3::device_test::count(trace, std::string(kStoredTarget) + "650") == 1);
        CHECK(last_written(trace, kMaxChSetpointId) == 0x4600U);
        CHECK(last_written(trace, kFlowTargetId) == 0x4100U);
    }
}
