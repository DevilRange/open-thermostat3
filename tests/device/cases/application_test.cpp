// The whole application on simulated hardware. That its calls are those of the original is checked by comparing traces
// (compare.py); here are the rules that must hold in any case.
#include <doctest/doctest.h>

#include <cstdint>
#include <string>
#include <vector>

#include "cases/trace_lines.h"
#include "scenarios.h"

namespace {

using ot3::device_test::count;
using ot3::device_test::Lines;
using ot3::device_test::run_application;
using ot3::device_test::time_of_first;
using ot3::device_test::words_with_id;
using ot3::sim::Board;
using ot3::sim::FlashFault;

/// A word for the boiler, in the frame for the STM32.
const std::string kBoilerRequest = R"("uart": 1, "data": "a00004)";

/// Two words per second, as long as the boiler answers.
void check_two_per_second(const Lines& trace, long seconds) {
    CHECK(count(trace, kBoilerRequest) <= 2 * seconds);
    CHECK(count(trace, kBoilerRequest) >= (2 * seconds) - 1);
}

}  // namespace

TEST_CASE("asks the boiler, also if every other part of the unit is broken, and waits 2 s for each answer") {
    const Lines trace = run_application([](Board& board) { board.disconnect_stm32(); }, 10'500);
    CHECK(time_of_first(trace, kBoilerRequest) == 500.0);
    CHECK(count(trace, kBoilerRequest) == 5);
    CHECK(count(trace, "esp_restart") == 0);
}

TEST_CASE("mode heat in a cold room: heating is asked for only after the first reading of the room sensor") {
    const Lines trace = run_application(
        [](Board& board) {
            board.connect_aht20(19.0F);
            board.connect_gt911(0x5D);
            board.flash_namespace("ot-thermostat")["chMode"] = {.type = 's', .content = {'h', 'e', 'a', 't', 0}};
        },
        20'000);
    constexpr std::uint32_t kHeatingBit = 0x0100;
    const double first_reading_ms = time_of_first(trace, R"("address": 56, "length": 7)");
    CHECK(first_reading_ms > 5'000.0);
    bool has_asked = false;
    for (const ot3::device_test::SentWord& sent : ot3::device_test::words_to_boiler(trace)) {
        const bool asks = ((sent.word >> 16U) & 0xFFU) == 0 && (sent.word & kHeatingBit) != 0;
        CHECK_FALSE((asks && sent.time_ms < first_reading_ms));
        has_asked = has_asked || asks;
    }
    CHECK(has_asked);
}

TEST_CASE("the display wakes at a touch, and that touch presses nothing") {
    const Lines trace = run_application(
        [](Board& board) {
            board.connect_aht20();
            board.connect_gt911(0x5D, {{.from_ms = 65'000, .to_ms = 65'600, .x = 240, .y = 400}});
        },
        70'000);
    CHECK(count(trace, R"("duty": 301)") > 0);                                // dimmed
    CHECK(count(trace, R"("LCD_CAM.LCD_CLOCK", "value": "5f920406")") == 1);  // off
    CHECK(count(trace, R"("panel_command", "cmd": "29")") == 2);              // start and wake
    const double woken_at = time_of_first(trace, R"("LCD_CAM.LCD_USER", "value": "79902000")");
    CHECK(woken_at < 1000.0);  // the first one is the start
}

TEST_CASE("the finger is followed in every pass, only a darker display does it in every 7th") {
    const auto looks_for_a_finger = [](std::uint8_t dimmed_brightness) {
        const Lines trace = run_application(
            [=](Board& board) {
                board.connect_aht20();
                board.connect_gt911(0x5D);
                auto& settings = board.flash_namespace("ot-thermostat");
                settings["DispActBright"] = {.type = 'b', .content = {27}};
                settings["DispDimBright"] = {.type = 'b', .content = {dimmed_brightness}};
                settings["DispDimTout"] = {.type = 'b', .content = {1}};
                settings["DispOffTout"] = {.type = 'b', .content = {0}};
            },
            20'000);
        return count(trace, R"("tx": "814e", "length")");
    };
    const long in_every_pass = looks_for_a_finger(27);
    CHECK(in_every_pass > 300);
    CHECK(looks_for_a_finger(200) == in_every_pass);
    CHECK(looks_for_a_finger(26) < in_every_pass / 4);
}

TEST_CASE("the AHT20 is added to the bus once, however often it is looked for") {
    const Lines trace = run_application([](Board& board) { board.connect_gt911(0x5D); }, 30'000);
    CHECK(count(trace, R"("i2c_master_bus_add_device", "address": 56)") == 1);
    CHECK(count(trace, R"("i2c_master_probe", "address": 56)") >= 10);
}

TEST_CASE("the unit is kept awake while it sends, and never for ever") {
    const Lines trace = ot3::device_test::run(ot3::device_test::scenarios().at("cold-start"), 20'000);
    const long taken = count(trace, R"("esp_pm_lock_acquire", "name": "stm32-tx")");
    CHECK(taken > 0);
    CHECK(count(trace, R"("esp_pm_lock_release", "name": "stm32-tx")") == taken);
    CHECK(count(trace, R"("esp_pm_lock_release", "name": "console-rx")") == 1);
}

TEST_CASE("whatever fails of the flash storage, the unit works, erases nothing and does not restart (B144)") {
    struct Case {
        FlashFault fault;
        bool only_once;
        long starts_of_flash;
        double first_request_ms;  // the second try comes after 100 ms
        bool stores;              // `mqttIdTopics`, at the first start
    };
    for (const Case& now :
         {Case{FlashFault::Init, false, 2, 600.0, false}, Case{FlashFault::Open, false, 2, 600.0, false},
          Case{FlashFault::Init, true, 2, 600.0, true}, Case{FlashFault::Open, true, 2, 600.0, true},
          Case{FlashFault::Read, false, 1, 500.0, true}, Case{FlashFault::Write, false, 1, 500.0, false}}) {
        CAPTURE(static_cast<int>(now.fault));
        CAPTURE(now.only_once);
        const Lines trace = run_application(
            [&](Board& board) {
                board.connect_aht20();
                board.connect_gt911(0x5D);
                board.break_flash(now.fault, now.only_once);
            },
            20'000);
        CHECK(time_of_first(trace, kBoilerRequest) == now.first_request_ms);
        check_two_per_second(trace, 20);
        CHECK(count(trace, R"("tx": "814e")") > 100);  // the main loop looks for a finger
        CHECK(count(trace, "nvs_flash_init") == now.starts_of_flash);
        CHECK((count(trace, R"("call": "nvs_set_u8", "key": "mqttIdTopics")") > 0) == now.stores);
        // The start values of the PID (decision 89): only a storage that was read without a fault is that of a new
        // unit.
        CHECK((count(trace, R"("call": "nvs_set_blob", "key": "pidKp")") > 0) == now.only_once);
        CHECK(count(trace, "nvs_flash_erase") == 0);
        CHECK(count(trace, "esp_restart") == 0);
    }
}

TEST_CASE("with a storage that cannot be opened, heat switched on at the screen heats until the restart (B144)") {
    constexpr std::uint16_t kButtonsHeat = 172;
    constexpr std::uint16_t kButtonsWarmer = 278;
    for (const FlashFault fault : {FlashFault::Init, FlashFault::Open, FlashFault::Write}) {
        CAPTURE(static_cast<int>(fault));
        const Lines trace = run_application(
            [&](Board& board) {
                board.connect_aht20();  // 21.0 degrees
                std::vector<ot3::sim::Finger> fingers{{.from_ms = 8'000, .to_ms = 8'300, .x = kButtonsHeat, .y = 386}};
                for (const double from_ms : {9'000.0, 10'000.0, 11'000.0, 12'000.0}) {
                    fingers.push_back({.from_ms = from_ms, .to_ms = from_ms + 300, .x = kButtonsWarmer, .y = 440});
                }
                board.connect_gt911(0x5D, fingers);
                board.break_flash(fault);
            },
            300'000);
        const auto requests = words_with_id(trace, 0);
        REQUIRE(requests.size() > 100);
        CHECK(requests.front() == 0x00002200U);  // the mode is off: only hot water, and summer
        CHECK(requests[requests.size() / 4] == 0x00000300U);
        CHECK(requests.back() == 0x00000300U);
        CHECK((words_with_id(trace, 1).back() & 0xFFFFU) > 0x0A00U);
        CHECK(count(trace, "nvs_flash_erase") == 0);
        CHECK(count(trace, "esp_restart") == 0);
    }
}

TEST_CASE("without the network library the unit works, only without a clock (B144)") {
    const Lines trace = run_application([](Board& board) { board.break_network(); }, 10'000);
    check_two_per_second(trace, 10);
    CHECK(count(trace, "sntp") == 0);
    CHECK(count(trace, "esp_restart") == 0);
}

TEST_CASE("a cold room and the mode heat: the boiler gets a request for heat and a higher target") {
    const Lines trace = run_application(
        [](Board& board) {
            board.connect_aht20();
            board.connect_gt911(0x5D);
            auto& settings = board.flash_namespace("ot-thermostat");
            settings["chMode"] = {.type = 's', .content = {'h', 'e', 'a', 't', 0}};
            settings["roomSp"] = {.type = 'x', .content = {0x00, 0x00, 0xC8, 0x41}};  // 25.0
        },
        30'000);
    const auto requests = words_with_id(trace, 0);
    const auto targets = words_with_id(trace, 1);
    REQUIRE_FALSE(requests.empty());
    REQUIRE_FALSE(targets.empty());
    CHECK(requests.back() == 0x00000300U);  // heating and hot water, no summer mode
    CHECK((targets.back() & 0xFFFFU) > 0x0A00U);
}

TEST_CASE("without its panel the unit heats all the same") {
    const Lines trace = run_application(
        [](Board& board) {
            board.connect_aht20();
            board.connect_gt911(0x5D, {{.from_ms = 5'000, .to_ms = 6'000, .x = 240, .y = 400}});
            board.break_panel();
        },
        100'000);
    check_two_per_second(trace, 100);
    CHECK(count(trace, "panel_command") == 0);
    CHECK(count(trace, "esp_restart") == 0);
}

TEST_CASE("a GT911 that dies after the search is given up after six starts and never asked again") {
    const Lines trace = run_application(
        [](Board& board) {
            board.connect_gt911(0x5D);
            board.break_i2c_at(250);
        },
        30'000);
    CHECK(count(trace, R"("tx": "8047")") == 6);
    CHECK(count(trace, R"("tx": "814e")") == 0);
    CHECK(count(trace, "i2c_master_bus_reset") == 5);
    CHECK(time_of_first(trace, kBoilerRequest) == 500.0);
    CHECK(count(trace, kBoilerRequest) >
          40);  // two per second as soon as the main loop runs and hands over the answers
}

TEST_CASE("a GT911 that is found at 0x14 is started at 0x5D, as in the original") {
    const Lines trace = run_application(
        [](Board& board) {
            board.connect_gt911(0x14);
            board.connect_gt911(0x5D);
        },
        1'000);
    CHECK(count(trace, R"("i2c_master_bus_add_device", "address": 93)") == 1);
    CHECK(count(trace, R"("i2c_master_bus_add_device", "address": 20)") == 0);
    CHECK(count(trace, R"("gpio_set_level", "gpio": 10, "level": 1)") == 0);
    CHECK(count(trace, R"("tx": "8047")") == 1);
}
