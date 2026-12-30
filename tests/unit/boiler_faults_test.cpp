#include "ot3/boiler_faults.h"

#include <doctest/doctest.h>

#include <string>

namespace {

using ot3::BoilerFaults;

TEST_CASE("each fault of the boiler has its name, the other bits have none") {
    CHECK(BoilerFaults(0x00).text().empty());
    CHECK(BoilerFaults(0x01).text() == "service required");
    CHECK(BoilerFaults(0x02).text().empty());
    CHECK(BoilerFaults(0x04).text() == "low water pressure");
    CHECK(BoilerFaults(0x08).text() == "gas/flame fault");
    CHECK(BoilerFaults(0x10).text() == "air pressure fault");
    CHECK(BoilerFaults(0x20).text() == "water over-temp");
    CHECK(BoilerFaults(0x40).text().empty());
    CHECK(BoilerFaults(0x80).text().empty());
}

TEST_CASE("several faults are joined") {
    CHECK(BoilerFaults(0x06).text() == "low water pressure");
    CHECK(BoilerFaults(0x24).text() == "low water pressure, water over-temp");
    CHECK(BoilerFaults(0xFF).text() ==
          "service required, low water pressure, gas/flame fault, air pressure fault, water over-temp");
}

}  // namespace
