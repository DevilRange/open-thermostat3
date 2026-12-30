// Numbers that arrive as text over MQTT and REST: any bytes.
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include "accepted.h"
#include "fuzz_check.h"
#include "ot3/number_text.h"

namespace {

ot3::test::Accepted number_read("number read");
ot3::test::Accepted whole_read("whole number read");

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    using namespace ot3::control;
    const std::string text(reinterpret_cast<const char*>(data), size);
    const auto number = parse_number(text);
    const auto whole = parse_unsigned(text);
    ot3::test::require(!number || std::isfinite(*number));
    number_read.count_if(number.has_value());
    whole_read.count_if(whole.has_value());

    const std::string padded = " \t" + text + "\r\n ";
    ot3::test::require(parse_number(padded) == number);
    ot3::test::require(parse_unsigned(padded) == whole);
    if (whole) {
        ot3::test::require(parse_unsigned(std::to_string(*whole)) == whole);
        ot3::test::require(number && *number == static_cast<float>(*whole));
    }
    return 0;
}
