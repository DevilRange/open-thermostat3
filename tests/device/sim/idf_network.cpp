// Simulated ESP-IDF functions for the network. See idf_system.cpp.
#include <esp_netif.h>
#include <esp_sntp.h>

#include "sim/board.h"
#include "sim/kernel.h"

using ot3::sim::Kernel;

esp_err_t esp_netif_init() {
    Kernel::current().record("esp_netif_init");
    using ot3::sim::Board;
    const Board& board = Board::current();
    while (board.network_start() == Board::NetworkStart::Hangs) {
        Kernel::current().sleep_ms(1'000);
    }
    if (board.network_start() == Board::NetworkStart::Crashes) {
        Kernel::current().record("crash");
        Kernel::current().end_task();
    }
    return board.network_works() ? ESP_OK : ESP_FAIL;
}

void esp_sntp_setoperatingmode(esp_sntp_operatingmode_t mode) {
    Kernel::current().record("esp_sntp_setoperatingmode", {{"mode", mode}});
}
void esp_sntp_servermode_dhcp(bool enable) {
    Kernel::current().record("esp_sntp_servermode_dhcp", {{"enable", enable ? 1 : 0}});
}
void esp_sntp_setservername(unsigned char index, const char* server) {
    Kernel::current().record("esp_sntp_setservername", {{"index", index}, {"server", server}});
}
void esp_sntp_init() {
    Kernel::current().record("esp_sntp_init");
}
void esp_sntp_stop() {
    Kernel::current().record("esp_sntp_stop");
}
