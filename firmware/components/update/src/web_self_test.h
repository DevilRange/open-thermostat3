#pragma once

namespace ot3::update {

/// Whether the web server of this thermostat answers a request to its own address. Takes up to two seconds.
[[nodiscard]] bool is_web_server_answering();

}  // namespace ot3::update
