#pragma once

#include <span>

#include "ot3/network/extra_route.h"
#include "ot3/network/unit.h"
#include "wifi_part.h"

/// The web server as the rest of the network sees it. The PC simulation has a small one of its own.
namespace ot3::network {

/// Once, after the network library has started. All of them live for ever.
void start_web(Unit& unit, WifiPart& wifi, std::span<const ExtraRoute> extra_routes);
/// In every pass of the main loop.
void pass_web();

}  // namespace ot3::network
