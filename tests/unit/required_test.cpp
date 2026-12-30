// A struct that somebody has to fill as a whole cannot be made without its values (coding standard, "Correctness on
// this device", 3). So neither `T x;` nor `T x{};`, an `emplace()` without values or a field left out compiles.
#include "ot3/required.h"

#include <doctest/doctest.h>

#include <cstdint>
#include <type_traits>

#include "ot3/hybrid_pass.h"
#include "ot3/mqtt_commands.h"
#include "ot3/mqtt_live.h"
#include "ot3/update/firmware_file.h"
#include "ot3/update/request_rules.h"
#include "ot3/update/state_text.h"

namespace ot3 {
namespace {

template <typename... Structs>
constexpr bool kNeedValues = (!std::is_default_constructible_v<Structs> && ...);

static_assert(kNeedValues<hybrid::Inputs, hybrid::Pass, mqtt::SourceReport, mqtt::BluetoothReport, mqtt::Recipient,
                          mqtt::Received, update::Thermostat, update::RequestHead, update::UpdateState>);

struct Sample {
    Required<std::uint32_t> now_ms;
    float value = 1.0F;
};
template <typename T>
concept TakesValueAlone = requires { T{.value = 2.0F}; };
static_assert(!TakesValueAlone<Sample>);
static_assert(std::is_convertible_v<bool, Required<bool>>);
static_assert(!std::is_convertible_v<int, Required<bool>>);
static_assert(!std::is_convertible_v<const char*, Required<bool>>);
static_assert(std::is_convertible_v<int, Required<std::uint32_t>>);
static_assert(sizeof(Required<std::uint32_t>) == sizeof(std::uint32_t));

TEST_CASE("a required field is given, read and changed like the plain value") {
    Sample sample{.now_ms = 5};
    CHECK(sample.now_ms == 5);
    sample.now_ms = sample.now_ms + 2;
    CHECK(sample.now_ms == 7);
    CHECK(sample.value == 1.0F);
}

}  // namespace
}  // namespace ot3
