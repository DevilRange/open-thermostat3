#pragma once

#include <doctest/doctest.h>
#include <esp_system.h>

#include <cstdint>
#include <string_view>
#include <vector>

#include "cases/trace_lines.h"
#include "crash_memory.h"
#include "scenarios.h"
#include "sim/board.h"

/// Starts after crashes, in a room that wants heat, and what is looked for in them (design decision 68).
namespace ot3::device_test {

using sim::Board;

/// A start before the one that is tested.
inline void start_before(bool is_after_crash) {
    update::Digest build{};
    build.fill(1);  // of the simulated version
    update::EarlyCrashes crashes = update::early_crashes();
    static_cast<void>(crashes.note_start(is_after_crash, build));
    crashes.decide(false, {});
}

/// The unit has crashed `crashes` times in a row, each time soon after its start, the last time just now. This start
/// counts too: five make it a reduced one, six the second step.
inline void crash(Board& board, std::uint32_t crashes) {
    start_before(false);
    for (std::uint32_t i = 1; i < crashes; ++i) {
        start_before(true);
    }
    board.set_last_run({.reset_reason = ESP_RST_PANIC});
    board.damage_other_slot_at(0);  // no version to go back to
}

inline sim::Bytes stored_text(std::string_view text) {
    sim::Bytes content(text.begin(), text.end());
    content.push_back(0);
    return content;
}

/// Mode heat. `source`: setting `tempSource`. The owner does not want the built-in sensor to stand in. `on_failure`:
/// the wish to go on heating if the sensor fails.
inline void set_heating(Board& board, std::uint8_t source, bool on_failure) {
    auto& settings = board.flash_namespace("ot-thermostat");
    settings["chMode"] = {.type = 's', .content = stored_text("heat")};
    settings["tempSource"] = {.type = 'i', .content = {source, 0, 0, 0}};
    settings["bleSensorAddr"] = {.type = 's', .content = stored_text("a4:c1:38:12:34:56")};
    board.flash_namespace("nvs1/ot3")["sensorFallback"] = {.type = 'b', .content = {0}};
    settings["heatSensFail"] = {.type = 'b', .content = {on_failure ? std::uint8_t{1} : std::uint8_t{0}}};
}

/// The same in a cold room, with the built-in sensor.
inline void heat_cold_room(Board& board, std::uint8_t source) {
    board.connect_aht20(17.0F);
    set_heating(board, source, false);
}

/// The words with the wish for heating, or the ones without it.
inline std::vector<SentWord> wishes(const Lines& trace, bool for_heat) {
    constexpr std::uint32_t kHeatingBit = 0x0100;
    std::vector<SentWord> found;
    for (const SentWord& sent : words_to_boiler(trace)) {
        if (((sent.word >> 16U) & 0xFFU) == 0 && ((sent.word & kHeatingBit) != 0) == for_heat) {
            found.push_back(sent);
        }
    }
    return found;
}

inline bool asks_for_heat(const Lines& trace) {
    return !wishes(trace, true).empty();
}

/// Nothing of the network, nor of the parts that need it, was touched.
inline void check_without_network(const Lines& trace) {
    for (const char* call : {"esp_netif_init", "esp_sntp", "nimble_port_init", "start_mqtt"}) {
        CAPTURE(call);
        CHECK(count(trace, call) == 0);
    }
}

}  // namespace ot3::device_test
