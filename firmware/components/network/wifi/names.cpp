#include "names.h"

#include <algorithm>
#include <array>

#include "cut.h"

namespace ot3::network {

Names names_of(const mqtt::MacAddress& mac) {
    constexpr std::size_t kIdPlace = 6;  // the last three bytes
    const mqtt::DeviceId id(mac);
    std::array<char, 2 * mqtt::kMacLength> small{};
    std::ranges::transform(id.text(), small.begin(), [](char digit) {
        return digit >= 'A' && digit <= 'F' ? static_cast<char>(digit - 'A' + 'a') : digit;
    });
    const std::string_view end = rest_after({small.data(), small.size()}, kIdPlace);
    Names names;
    names.host.add("diyless-thermostat-").add(end);
    names.instance.add("DIYless Thermostat ").add(end);
    names.mac.add(id.client_id());
    return names;
}

}  // namespace ot3::network
