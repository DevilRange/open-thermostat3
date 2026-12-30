#include "web_part.h"

#include <esp_app_desc.h>

#include <optional>

#include "web_server.h"

namespace ot3::network {

namespace {

std::optional<WebServer>& server() {
    static std::optional<WebServer> instance;
    return instance;
}

}  // namespace

void start_web(Unit& unit, WifiPart& wifi, std::span<const ExtraRoute> extra_routes) {
    server().emplace(unit, wifi, std::data(esp_app_get_description()->version), extra_routes);
}

void pass_web() {
    if (std::optional<WebServer>& web = server(); web.has_value()) {
        web->pass();
    }
}

}  // namespace ot3::network
