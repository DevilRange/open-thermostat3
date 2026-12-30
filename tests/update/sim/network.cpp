#include "sim/network.h"

#include <esp_netif.h>
#include <lwip/sockets.h>

#include <algorithm>
#include <cstring>

using ot3::update_test::simulated_network;

namespace ot3::update_test {

SimulatedNetwork& simulated_network() {
    static SimulatedNetwork network;
    return network;
}

}  // namespace ot3::update_test

esp_netif_t* esp_netif_get_default_netif() {
    static esp_netif_t interface;
    return simulated_network().own_address.has_value() ? &interface : nullptr;
}

esp_err_t esp_netif_get_ip_info(esp_netif_t* /*interface*/, esp_netif_ip_info_t* info) {
    info->ip.addr = simulated_network().own_address.value_or(0);
    return ESP_OK;
}

int lwip_connect(int socket, const sockaddr* address, socklen_t length) {
    sockaddr_in target{};
    std::memcpy(&target, address, std::min<std::size_t>(length, sizeof(target)));
    simulated_network().asked_address = target.sin_addr.s_addr;
    simulated_network().asked_port = ntohs(target.sin_port);
    target.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    target.sin_port = htons(simulated_network().port);
    return ::connect(socket, reinterpret_cast<const sockaddr*>(&target), sizeof(target));
}
