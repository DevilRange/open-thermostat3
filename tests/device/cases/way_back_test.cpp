// Back to the version in the other slot, from the request to the restart (F08, section 9; F11, B.2): what is saved and
// what of ours is removed, and in which order.
#include <doctest/doctest.h>

#include <algorithm>
#include <string>
#include <string_view>

#include "cases/trace_lines.h"
#include "scenarios.h"

namespace {

using ot3::device_test::count;
using ot3::device_test::Lines;
using ot3::device_test::run_application;
using ot3::device_test::time_of_first;
using ot3::sim::Board;
using ot3::sim::FlashEntry;

constexpr const char* kChosen = "update: the other version is chosen";
constexpr const char* kRemoved = R"("nvs_erase_all", "namespace": "nvs1/ot3")";

const FlashEntry kFloor38{.type = 'x', .content = {0x00, 0x00, 0x18, 0x42}};
const FlashEntry kMark{.type = 's', .content = {'3', '.', '0', 0}};

/// A unit with a setting of ours; its user goes back after 20 s and 1 s later changes the heating at the wall.
Lines go_back(bool to_vendors, const std::string& body) {
    return run_application(
        [&](Board& board) {
            board.flash_namespace("nvs1/ot3")["pidFloor"] = kFloor38;
            board.flash_namespace("ot-thermostat")["OtaMark"] = kMark;
            if (to_vendors) {
                board.set_vendors_in_other_slot();
            }
            board.set_browser({.at_ms = 20'000, .address = "/ota-back", .body = body});
            constexpr std::uint16_t kButtonsHeat = 172;
            board.connect_gt911(0x5D, {{.from_ms = 21'000, .to_ms = 21'300, .x = kButtonsHeat, .y = 386}});
        },
        30'000);
}

/// What was written after the other version was chosen and up to the restart.
Lines end_of(const Lines& trace) {
    const auto has = [](std::string_view text) {
        return [text](const std::string& line) { return line.find(text) != std::string::npos; };
    };
    const auto chosen = std::ranges::find_if(trace, has(kChosen));
    const auto restart = std::find_if(chosen, trace.end(), has("esp_restart"));
    REQUIRE(restart != trace.end());
    return {chosen, restart};
}

}  // namespace

TEST_CASE("back to the vendor's version without the settings of ours: they go last, after everything was saved") {
    const Lines trace = go_back(true, R"({"removeExtras":true})");
    const Lines end = end_of(trace);
    CHECK(count(end, kRemoved) == 1);
    CHECK(count(end, R"("key": "chMode")") == 1);
    const auto place = [&end](std::string_view text) {
        return std::ranges::find_if(end,
                                    [text](const std::string& line) { return line.find(text) != std::string::npos; });
    };
    CHECK(place(R"("key": "chMode")") < place(kRemoved));
    CHECK(count({place(kRemoved), end.end()}, "nvs_set") == 0);
    CHECK(count(trace, R"("nvs_erase_all")") == 1);  // the record of the update stays
}

TEST_CASE("without memory for the task nothing is chosen and nothing restarts") {
    const Lines trace = run_application(
        [](Board& board) {
            board.set_vendors_in_other_slot();
            board.set_browser({.at_ms = 20'000, .address = "/ota-back", .body = "{}"});
            board.refuse_task("OTA", 15'000);
        },
        40'000);
    CHECK(count(trace, kChosen) == 0);
    CHECK(count(trace, "esp_restart") == 0);
}

TEST_CASE("back with the settings of ours, and back to one of our versions: nothing is removed") {
    for (const auto& [to_vendors, body] :
         {std::pair{true, "{}"}, std::pair{true, ""}, std::pair{false, R"({"removeExtras":true})"}}) {
        CAPTURE(to_vendors);
        CAPTURE(body);
        const Lines end = end_of(go_back(to_vendors, body));
        CHECK(count(end, "nvs_erase_all") == 0);
        CHECK(count(end, R"("key": "chMode")") == 1);
    }
}

TEST_CASE("the mark with which the vendor's version begins a download is empty before it starts") {
    const Lines end = end_of(go_back(true, "{}"));
    const auto mark = std::ranges::find_if(
        end, [](const std::string& line) { return line.find(R"("key": "OtaMark")") != std::string::npos; });
    REQUIRE(mark != end.end());
    CHECK(mark->find("3.0") == std::string::npos);
}

TEST_CASE("the page has two and a half seconds to see the end before the restart") {
    const Lines trace = go_back(true, "{}");
    const double chosen_ms = time_of_first(trace, kChosen);
    CHECK(chosen_ms >= 20'000);
    CHECK(chosen_ms < 21'500);
    const double restarted_ms = time_of_first(trace, "esp_restart");
    CHECK(restarted_ms >= chosen_ms + 2500);
    CHECK(restarted_ms < chosen_ms + 3500);
}
