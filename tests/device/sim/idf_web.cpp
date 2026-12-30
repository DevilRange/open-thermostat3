// The simulation has no web server. There is one browser for the addresses of other parts, and a test can ask the unit
// itself (Board::unit()). The Wi-Fi finds nothing by itself (wifi_radio.h). The emulator shows the real server
// (tests/network/emulated), and tests/network what the unit makes of the events of a Wi-Fi.
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <algorithm>
#include <array>

#include "ot3/board/time.h"
#include "ot3/network/unit.h"
#include "sim/board.h"
#include "web_double.h"
#include "web_part.h"
#include "wifi_driver.h"

namespace ot3::network {

namespace {

void ask(std::span<const ExtraRoute> routes, const sim::Board::Browser& browser) {
    const std::size_t length = browser.body.size() + browser.missing_bytes;
    update_test::begin_request(browser.address, browser.body, length);
    update_test::web().hears = [](const std::string& text) {
        sim::Kernel::current().record("web_answer", {{"text", text}});
    };
    update_test::web().gets_back = [] { sim::Kernel::current().record("web_connection_back"); };
    if (browser.missing_bytes > 0) {
        update_test::WebDouble& web = update_test::web();
        web.wait = [](std::uint32_t milliseconds) { board::wait_ms(milliseconds); };
        web.pause_ms = browser.pause_ms;
        web.most_at_once = 100;
        web.closes_after_body = true;
    }
    const update::RequestHead head{
        .sender = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xFF, 192, 168, 7, 20},
        .host = "192.168.7.30",
        .origin = {},
        .content_type = browser.address == "/fw-upload" ? "application/octet-stream" : "application/json",
        .length = length,
        .is_in_setup = false,
    };
    const auto route = std::ranges::find(routes, std::string_view(browser.address), &ExtraRoute::path);
    static_cast<void>(route->handler(&update_test::web().request, head, route->context));
}

/// The task of the web server with what the browser of the test asks.
void browse(void* routes) {
    const std::span<const ExtraRoute> known = *static_cast<std::span<const ExtraRoute>*>(routes);
    const sim::Board::Browser browser = *sim::Board::current().browser();
    board::wait_ms(static_cast<std::uint32_t>(browser.at_ms) - board::now_ms());
    if (browser.asks_state_first) {
        ask(known, {.address = "/ota-state", .body = ""});
    }
    ask(known, browser);
    vTaskDelete(nullptr);
}

}  // namespace

void start_web(Unit& unit, WifiPart& /*wifi*/, std::span<const ExtraRoute> extra_routes) {
    sim::Board::current().set_unit(unit);
    constexpr std::size_t kStack = 6144;
    static std::array<StackType_t, kStack> stack;
    static StaticTask_t task;
    static std::span<const ExtraRoute> routes;
    routes = extra_routes;
    if (sim::Board::current().browser().has_value()) {
        xTaskCreateStaticPinnedToCore(browse, "httpd", stack.size(), &routes, 5, stack.data(), &task, tskNO_AFFINITY);
    }
}
void pass_web() {}

mqtt::MacAddress read_mac() {
    return {0x02, 0x00, 0x00, 0x00, 0x00, 0x01};
}
Radio& open_radio(Storage /*storage*/, const Names& /*names*/) {
    return sim::Board::current().wifi();
}
void forget_stored_network() {
    sim::Kernel::current().record("forget_stored_network");
    sim::Board::current().wifi().forget();
}
void announce(const Names& /*names*/) {}
void serve_setup_dns(const Ipv4& /*address*/) {}
void close_setup_dns() {}

}  // namespace ot3::network
