// Room temperatures that are sent to the unit, by MQTT or by HTTP: they come in the middle of a pass of the main loop,
// after it has read the clock. The whole program has to heat with them from the first one on.
#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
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
using ot3::device_test::run_application;
using ot3::device_test::SentWord;
using ot3::device_test::words_to_boiler;
using ot3::sim::Board;

/// Nothing here needs a password.
class NoCrypto final : public Crypto {
public:
    void fill_with_random(std::span<std::uint8_t> target) override { std::ranges::fill(target, std::uint8_t{0}); }
    void start_hash() override {}
    void add_to_hash(std::span<const std::uint8_t> /*piece*/) override {}
    [[nodiscard]] Digest finish_hash() override { return {}; }
};

void send_by_mqtt(Unit& unit) {
    static NoCrypto crypto;
    static std::vector<char> memory(ot3::mqtt::kLongestIncoming);
    const ot3::mqtt::DeviceId id(ot3::mqtt::MacAddress{1, 2, 3, 4, 5, 6});
    Commands commands(unit, crypto, id, memory);
    const ot3::mqtt::Topics topics(id, true);
    const auto topic = topics.command("temperature");
    commands.take({.topic = topic.view(), .payload = "19.0", .total = 4, .retained = Retained(false)});
}

void send_by_http(Unit& unit) {
    static NoCrypto crypto;
    static std::vector<char> memory(4'096);
    static Readings readings;
    WebRequests requests(unit, crypto, memory, readings);
    Request request;
    request.method = Method::Post;
    request.path = "/api/set";
    request.body = R"({"roomTemp":19.0})";
    static_cast<void>(requests.answer(request, 60));
}

/// Mode heat, target 21, room temperature from outside. A value of 19.0 comes once a minute, and the main loop takes it
/// 5 ms after the start of a pass.
Lines run(void (*send)(Unit&)) {
    return run_application(
        [send](Board& board) {
            board.connect_aht20(21.5F);
            board.console().read_takes_ms = 5;
            board.break_panel();
            auto& settings = board.flash_namespace("ot-thermostat");
            settings["chMode"] = {.type = 's', .content = {'h', 'e', 'a', 't', 0}};
            settings["roomSp"] = {.type = 'x', .content = {0x00, 0x00, 0xA8, 0x41}};  // 21.0
            settings["tempSource"] = {.type = 'i', .content = {1, 0, 0, 0}};
            board.set_visitor([send, next_ms = 20'000U](Unit& unit) mutable {
                if (ot3::board::now_ms() >= next_ms) {
                    next_ms += 60'000;
                    send(unit);
                }
            });
        },
        600'000);
}

}  // namespace

TEST_CASE("the whole program heats from the first sent room temperature on, by MQTT and by HTTP") {
    constexpr double kFirstMs = 20'000;
    constexpr double kSoonMs = 25'000;  // a word to the boiler may take so long
    constexpr std::uint32_t kStatusId = 0;
    constexpr std::uint32_t kHeating = 0x0100;
    for (const auto send : {send_by_mqtt, send_by_http}) {
        CAPTURE(send == send_by_http);
        int before = 0;
        int after = 0;
        for (const SentWord& sent : words_to_boiler(run(send))) {
            const bool is_after = sent.time_ms > kSoonMs;
            if (((sent.word >> 16U) & 0xFFU) != kStatusId || (sent.time_ms > kFirstMs && !is_after)) {
                continue;
            }
            CAPTURE(sent.time_ms);
            CHECK(((sent.word & kHeating) != 0) == is_after);
            (is_after ? after : before) += 1;
        }
        CHECK(before > 0);
        CHECK(after > 100);
    }
}
