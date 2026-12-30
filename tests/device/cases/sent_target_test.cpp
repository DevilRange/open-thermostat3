// B86 with B60 in the whole program (docs/design-decisions.md, 20): a room target that somebody sends, by MQTT or over
// the WebSocket of the page. The control, the screen and the storage have to agree on it, and the screen stores nothing
// itself.
#include <doctest/doctest.h>
#include <lvgl.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "cases/trace_lines.h"
#include "commands.h"
#include "ot3/board/time.h"
#include "ot3/mqtt_topics.h"
#include "ot3/network/readings.h"
#include "scenarios.h"
#include "web_requests.h"

namespace {

using namespace ot3::network;
using ot3::device_test::Lines;
using ot3::sim::Board;

constexpr std::uint32_t kSentMs = 25'000;
constexpr double kShownMs = 27'000;
constexpr std::uint32_t kEndMs = 150'000;  // the target goes to the boiler once a minute
constexpr std::uint8_t kRoomTargetId = 16;

/// Nothing here needs a password.
class NoCrypto final : public Crypto {
public:
    void fill_with_random(std::span<std::uint8_t> target) override { std::ranges::fill(target, std::uint8_t{0}); }
    void start_hash() override {}
    void add_to_hash(std::span<const std::uint8_t> /*piece*/) override {}
    [[nodiscard]] Digest finish_hash() override { return {}; }
};

void send_by_mqtt(Unit& unit, std::string_view target) {
    static NoCrypto crypto;
    static std::vector<char> memory(ot3::mqtt::kLongestIncoming);
    const ot3::mqtt::DeviceId id(ot3::mqtt::MacAddress{1, 2, 3, 4, 5, 6});
    Commands commands(unit, crypto, id, memory);
    const auto topic = ot3::mqtt::Topics(id, true).command("targetTemperature");
    commands.take({.topic = topic.view(), .payload = target, .total = target.size(), .retained = Retained(false)});
}

void send_by_socket(Unit& unit, std::string_view target) {
    static NoCrypto crypto;
    static std::vector<char> memory(4'096);
    static Readings readings;
    WebRequests requests(unit, crypto, memory, readings);
    requests.take_message("c_target=" + std::string(target));
}

void collect_texts(const lv_obj_t* object, std::string& all) {
    if (lv_obj_has_flag(object, LV_OBJ_FLAG_HIDDEN)) {
        return;
    }
    if (lv_obj_check_type(object, &lv_label_class)) {
        all += '[' + std::string(lv_label_get_text(object)) + ']';
    }
    for (std::uint32_t i = 0; i < lv_obj_get_child_cnt(object); ++i) {
        collect_texts(lv_obj_get_child(object, static_cast<std::int32_t>(i)), all);
    }
}

/// The heating page is on show, because the original stored what it showed there. Heating is on, the room has 19
/// degrees, the target is 21, and the dial goes from 18 to 25.
Lines run(void (*send)(Unit&, std::string_view), const std::string& target) {
    return ot3::device_test::run_application(
        [&](Board& board) {
            board.connect_aht20(19.0F);
            board.connect_gt911(0x5D);
            auto& settings = board.flash_namespace("ot-thermostat");
            settings["chMode"] = {.type = 's', .content = {'h', 'e', 'a', 't', 0}};
            settings["roomSp"] = {.type = 'x', .content = {0x00, 0x00, 0xA8, 0x41}};
            settings["RoomSpMin"] = {.type = 'b', .content = {18}};
            settings["RoomSpMax"] = {.type = 'b', .content = {25}};
            board.set_visitor([send, target, is_sent = false](Unit& unit) mutable {
                if (!is_sent && ot3::board::now_ms() >= kSentMs) {
                    is_sent = true;
                    send(unit, target);
                }
            });
            board.kernel().at(kShownMs, [&board] {
                std::string all;
                collect_texts(lv_scr_act(), all);
                board.kernel().record("shown", {{"texts", all}});
            });
        },
        kEndMs);
}

struct Row {
    std::string sent;
    std::string shown;
    std::uint32_t told;  ///< to the boiler, in 1/256 degrees
    std::string stored;  ///< the bytes of the number; empty: the old one stays, nothing is written
};
const std::array kRows{
    Row{.sent = "21.3", .shown = "21.3", .told = 0x154D, .stored = "6666aa41"},  // between two steps of 0.5
    Row{.sent = "24", .shown = "24.0", .told = 0x1800, .stored = "0000c041"},
    Row{.sent = "40", .shown = "25.0", .told = 0x1900, .stored = "0000c841"},
    Row{.sent = "5", .shown = "18.0", .told = 0x1200, .stored = "00009041"},
    Row{.sent = "warm", .shown = "21.0", .told = 0x1500, .stored = ""},
    Row{.sent = "nan", .shown = "21.0", .told = 0x1500, .stored = ""},
};

}  // namespace

TEST_CASE("B86: control, screen and storage take a sent room target as it is, but not further than the dial goes") {
    for (const auto send : {send_by_mqtt, send_by_socket}) {
        CAPTURE(send == send_by_socket);
        for (const Row& row : kRows) {
            CAPTURE(row.sent);
            const Lines trace = run(send, row.sent);
            const std::string shown = ot3::device_test::line_with(trace, R"("call": "shown")");
            CAPTURE(shown);
            CHECK(shown.find('[' + row.shown) != std::string::npos);
            CHECK((ot3::device_test::words_with_id(trace, kRoomTargetId).back() & 0xFFFFU) == row.told);
            const std::string write = ot3::device_test::line_with(trace, R"("key": "roomSp")");
            CAPTURE(write);
            CHECK(ot3::device_test::count(trace, R"("key": "roomSp")") == (row.stored.empty() ? 0 : 1));
            CHECK((row.stored.empty() || write.find(row.stored) != std::string::npos));
        }
    }
}
