#include "ot3/boiler_faults.h"

#include <span>

namespace ot3 {

namespace {

struct Fault {
    unsigned flag = 0;
    std::string_view name;
};

// "Remote reset possible" (2) is not a fault, the last two bits are reserved.
constexpr std::array kFaults = {
    Fault{.flag = 0x01, .name = "service required"}, Fault{.flag = 0x04, .name = "low water pressure"},
    Fault{.flag = 0x08, .name = "gas/flame fault"},  Fault{.flag = 0x10, .name = "air pressure fault"},
    Fault{.flag = 0x20, .name = "water over-temp"},
};

}  // namespace

BoilerFaults::BoilerFaults(std::uint8_t flags) {
    for (const Fault& fault : kFaults) {
        if ((flags & fault.flag) == 0) {
            continue;
        }
        if (size_ != 0) {
            append(", ");
        }
        append(fault.name);
    }
}

void BoilerFaults::append(std::string_view part) {
    const std::span<char> target(text_);
    for (const char character : part) {
        target[size_] = character;
        ++size_;
    }
}

}  // namespace ot3
