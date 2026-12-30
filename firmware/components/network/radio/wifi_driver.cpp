#include "wifi_driver.h"

#include "wifi_radio.h"

namespace ot3::network {

Radio& open_radio(Storage storage, const Names& names) {
    static WifiRadio radio(storage, names);
    return radio;
}

void forget_stored_network() {
    WifiRadio::forget_without_driver();
}

}  // namespace ot3::network
