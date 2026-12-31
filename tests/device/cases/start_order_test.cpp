// The start of the unit: the link to the boiler comes first and depends on no radio (decision 0009).
#include <doctest/doctest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <optional>
#include <string>
#include <vector>

#include "cases/trace_lines.h"
#include "scenarios.h"

namespace {

using ot3::device_test::count;
using ot3::device_test::Lines;
using ot3::device_test::run_application;
using ot3::device_test::time_of_first;
using ot3::sim::Board;

constexpr std::uint32_t kRunMs = 100'000;
const std::string kBoilerTask =
    R"("call": "xTaskCreatePinnedToCore", "name": "OT", "stack": 3072, "priority": 3, "core": 1)";

/// Where this call is in the trace; its length if it is not in it.
std::size_t place_of(const Lines& trace, const std::string& text) {
    std::size_t place = 0;
    while (place < trace.size() && trace[place].find(text) == std::string::npos) {
        ++place;
    }
    return place;
}

/// The room temperature comes from a thermometer that nobody hears.
void choose_bluetooth(Board& board) {
    auto& settings = board.flash_namespace("ot-thermostat");
    settings["tempSource"] = {.type = 'i', .content = {2, 0, 0, 0}};
    const std::string address = "a4:c1:38:12:34:56";
    ot3::sim::Bytes text(address.begin(), address.end());
    text.push_back(0);
    settings["bleSensorAddr"] = {.type = 's', .content = text};
}

/// What went to the boiler and when.
std::vector<std::string> words_of(const Lines& trace) {
    std::vector<std::string> words;
    std::ranges::copy_if(trace, std::back_inserter(words), [](const std::string& line) {
        return line.find(R"("uart": 1, "data": "a00004)") != std::string::npos;
    });
    return words;
}

/// The longest time in which the main loop did not report to the watchdog, which restarts the unit after 30 s.
double longest_pause_of_main_ms(const Lines& trace) {
    double longest_ms = 0.0;
    std::optional<double> last_ms;
    for (const std::string& line : trace) {
        if (line.find(R"("esp_task_wdt_reset", "watched": "main")") != std::string::npos) {
            const double now_ms = ot3::device_test::time_of(line);
            longest_ms = std::max(longest_ms, now_ms - last_ms.value_or(now_ms));
            last_ms = now_ms;
        }
    }
    CHECK(last_ms.value_or(0.0) > kRunMs - 1'000.0);
    return longest_ms;
}

}  // namespace

TEST_CASE("the task of the boiler link is there before the radio starts, which does not keep it from its core") {
    const Lines trace = run_application([](Board& board) { board.connect_aht20(); }, 5'000);
    const std::size_t queue = place_of(trace, R"("call": "xQueueCreate", "length": 8, "item_size": 12)");
    const std::size_t link = place_of(trace, kBoilerTask);
    const std::size_t steps_back = place_of(trace, R"("task": "OT Init", "call": "vTaskPrioritySet", "priority": 1)");
    const std::size_t radio = place_of(trace, R"("task": "OT Init", "call": "nimble_port_init")");
    REQUIRE(radio < trace.size());
    CHECK(queue < link);
    CHECK(link < steps_back);
    CHECK(steps_back < radio);
}

TEST_CASE("a radio whose start never returns: the boiler gets the same words, and nothing restarts") {
    const auto run = [](bool hangs, bool is_chosen) {
        return run_application(
            [=](Board& board) {
                board.connect_aht20();
                if (hangs) {
                    board.radio().hang_start();
                }
                if (is_chosen) {
                    choose_bluetooth(board);
                }
            },
            kRunMs);
    };
    for (const bool is_chosen : {false, true}) {
        CAPTURE(is_chosen);
        const Lines hanging = run(true, is_chosen);
        CHECK(words_of(hanging) == words_of(run(false, is_chosen)));
        CHECK(words_of(hanging).size() >= (2 * kRunMs / 1'000) - 1);
        CHECK(count(hanging, "nimble_port_init") == 1);
        CHECK(count(hanging, "ble_gap_disc") == 0);
        CHECK(count(hanging, "esp_restart") == 0);
        CHECK(longest_pause_of_main_ms(hanging) < 1'000.0);
    }
}

TEST_CASE("a radio that is ready late listens at once, and its first scan starts") {
    const Lines trace = run_application(
        [](Board& board) {
            board.connect_aht20();
            board.radio().delay_start(7'000);
            choose_bluetooth(board);
        },
        15'000);
    const double ready_ms = time_of_first(trace, "nimble_port_freertos_init");
    CHECK(ready_ms >= 7'000.0);
    CHECK(time_of_first(trace, "ble_gap_disc") - ready_ms <= 100.0);
    CHECK(count(trace, "ble_gap_disc") == 1);  // 10 s each
}

TEST_CASE("without a Bluetooth thermometer the radio starts too and never listens") {
    const Lines trace = run_application([](Board& board) { board.connect_aht20(); }, kRunMs);
    CHECK(count(trace, "nimble_port_run") == 1);
    CHECK(count(trace, "ble_gap_disc") == 0);
}

TEST_CASE("the first word comes 500 ms after the reset of the STM32 is released, however long the network takes") {
    for (const std::uint32_t delay_ms : {0U, 400U, 600U, 3'000U}) {
        CAPTURE(delay_ms);
        const Lines trace = run_application(
            [=](Board& board) {
                board.connect_aht20();
                board.set_start_delay_ms(delay_ms);
            },
            6'000);
        const double released_ms = time_of_first(trace, R"("gpio_set_level", "gpio": 13, "level": 1)");
        const double first_ms = ot3::device_test::words_to_boiler(trace).at(0).time_ms;
        CHECK(released_ms == delay_ms);
        CHECK(first_ms >= released_ms + 500.0);
        CHECK(first_ms <= released_ms + 510.0);
        CHECK(place_of(trace, "uart_driver_install") < place_of(trace, "uart_write_bytes"));
    }
}

TEST_CASE("an STM32 that misses the first word: the next one comes 2.1 s later, and the link is in order") {
    // As in the original (spec 02, 4.12): silence repeats no word, so ID 3 waits for its next turn. It says what the
    // boiler can do besides heating, and nothing in the start waits for it.
    const auto start = [](unsigned missed_words) {
        return ot3::device_test::words_to_boiler(run_application(
            [=](Board& board) {
                board.connect_aht20();
                board.wake_stm32_after(missed_words);
            },
            60'000));
    };
    const auto id_of = [](const ot3::device_test::SentWord& sent) { return (sent.word >> 16U) & 0xFFU; };
    const auto words = start(1);
    const auto usual = start(0);
    REQUIRE(words.size() > 100);
    CHECK(words[0].time_ms == 500.0);
    CHECK(words[1].time_ms == 2'600.0);
    CHECK(words[2].time_ms <= 3'200.0);
    for (std::size_t word = 0; word < 100; ++word) {
        CAPTURE(word);
        CHECK(id_of(words[word]) == id_of(usual[word]));
    }
    const auto second =
        std::ranges::find_if(words.begin() + 1, words.end(), [&](const auto& sent) { return id_of(sent) == 3; });
    REQUIRE(second != words.end());
    CHECK(second->time_ms <= 51'000.0);
}

TEST_CASE("our own lines at INFO are switched on before anything else; ESP-IDF's parts write only warnings") {
    const Lines trace = run_application([](Board&) {}, 100);
    std::size_t last = 0;
    for (const std::string tag :
         {"OT", "burner", "hybrid", "start", "stm-update", "stm32", "update", "weather", "wifi-link"}) {
        CAPTURE(tag);
        const std::size_t place = place_of(trace, R"("esp_log_level_set", "tag": ")" + tag + R"(", "level": 3)");
        CHECK(place < trace.size());
        last = std::max(last, place);
    }
    CHECK(last < place_of(trace, "esp_task_wdt_reconfigure"));
    CHECK(place_of(trace, R"("tag": "wifi", "level": 3)") ==
          trace.size());  // at INFO the library tells the unit's number
}
