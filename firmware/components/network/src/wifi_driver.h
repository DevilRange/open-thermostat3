#pragma once

#include "names.h"
#include "ot3/mqtt_topics.h"
#include "ot3/network/unit.h"
#include "radio.h"

/// Wi-Fi driver, names in the network and the portal's DNS server, as the rest of the network sees them. There are
/// three: the real ones, those of the emulator, which has an Ethernet card instead, and quiet ones for the PC
/// simulation of the device. No error in here stops the unit.
namespace ot3::network {

[[nodiscard]] mqtt::MacAddress read_mac();
/// Once. The driver lives for ever.
[[nodiscard]] Radio& open_radio(Storage storage, const Names& names);
/// In a start without the driver (design decision 68): forgets the stored network, as Radio::forget() does otherwise.
void forget_stored_network();

/// Makes the unit known by its names (mDNS). Once, when there is a network for the first time.
void announce(const Names& names);

/// In every pass while the portal is open: answers the questions that have arrived. Does not wait.
void serve_setup_dns(const Ipv4& address);
void close_setup_dns();

}  // namespace ot3::network
