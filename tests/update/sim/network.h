#pragma once

#include <cstdint>
#include <optional>

namespace ot3::update_test {

/// What the firmware under test sees of the network. The addresses are in the order of the network.
struct SimulatedNetwork {
    std::optional<std::uint32_t> own_address;  ///< nothing: no interface
    std::uint16_t port = 0;                    ///< where the PC listens instead of port 80
    std::uint32_t asked_address = 0;           ///< the last one that was connected to
    std::uint16_t asked_port = 0;
};
[[nodiscard]] SimulatedNetwork& simulated_network();

}  // namespace ot3::update_test
