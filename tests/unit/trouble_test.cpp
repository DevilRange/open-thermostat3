// The order of spec 05d, section 6 (status line) and spec 03c, 4.7 (`c_error`), with our own lines between.
#include "ot3/trouble.h"

#include <doctest/doctest.h>

#include <array>
#include <string>
#include <string_view>

#include "ot3/boiler_faults.h"

namespace {

using ot3::first_trouble;
using ot3::kNoOwnTrouble;
using ot3::OwnTroubleSigns;
using ot3::Trouble;
using ot3::TroubleDetails;
using ot3::TroubleLine;
using ot3::TroubleSigns;

/// Everything that can be wrong is wrong.
constexpr TroubleSigns kAll{
    .boiler_lost = true,
    .boiler_fault = true,
    .boiler_service = true,
    .room_is_known = false,
    .mqtt_in_use = true,
    .mqtt_connected = false,
};
/// Nothing is wrong.
constexpr TroubleSigns kQuiet{
    .boiler_lost = false,
    .boiler_fault = false,
    .boiler_service = false,
    .room_is_known = true,
    .mqtt_in_use = false,
    .mqtt_connected = false,
};
constexpr OwnTroubleSigns kAllOwn{
    .without_network = true, .reduced_after_crashes = true, .builtin_stands_in = true, .storage_failed = true};

/// The line without a reason for the trouble.
std::string text_of(Trouble trouble) {
    return std::string(TroubleLine(trouble, {.fault_code = 7, .faults = {}, .mqtt_error = {}}).text());
}

/// The texts that come one after the other while the first trouble is put right each time.
template <typename Told, std::size_t size>
void put_right_one_by_one(OwnTroubleSigns ours, const std::array<Told, size>& expected) {
    TroubleSigns signs = kAll;
    for (const Told& text : expected) {
        CAPTURE(text);
        const Trouble trouble = first_trouble(signs, ours);
        CHECK(text_of(trouble) == text);
        switch (trouble) {
            case Trouble::BoilerLost:
                signs.boiler_lost = false;
                break;
            case Trouble::BoilerFault:
                signs.boiler_fault = false;
                break;
            case Trouble::BoilerService:
                signs.boiler_service = false;
                break;
            case Trouble::RoomSensor:
                signs.room_is_known = true;
                break;
            case Trouble::WithoutNetwork:
                ours.without_network = false;
                break;
            case Trouble::ReducedAfterCrashes:
                ours.reduced_after_crashes = false;
                break;
            case Trouble::BuiltInStandsIn:
                ours.builtin_stands_in = false;
                break;
            case Trouble::Storage:
                ours.storage_failed = false;
                break;
            case Trouble::Mqtt:
                signs.mqtt_connected = true;
                break;
            case Trouble::None:
                break;
        }
    }
    CHECK(first_trouble(signs, ours) == Trouble::None);
}

TEST_CASE("the first trouble is told: page, as the original") {
    constexpr std::array<std::string_view, 5> kLines = {
        "OT conn loss", "Boiler error 7", "Boiler service", "Sensor error", "MQTT error: Disconnected",
    };
    put_right_one_by_one(kNoOwnTrouble, kLines);
}

TEST_CASE("the first trouble is told: screen, with our own lines after the sensor error") {
    constexpr std::array<std::string_view, 9> kLines = {
        "OT conn loss",           "Boiler error 7",         "Boiler service",
        "Sensor error",           "No Wi-Fi after crashes", "Reduced after crashes",
        "Built-in sensor in use", "Storage error",          "MQTT error: Disconnected",
    };
    put_right_one_by_one(kAllOwn, kLines);
}

TEST_CASE("a failed room sensor: page and screen say it as the original, unless the built-in one stands in (F01)") {
    TroubleSigns signs = kQuiet;
    signs.room_is_known = false;
    CHECK(text_of(first_trouble(signs, kNoOwnTrouble)) == "Sensor error");
    OwnTroubleSigns screen = kNoOwnTrouble;
    CHECK(text_of(first_trouble(signs, screen)) == "Sensor error");

    signs.room_is_known = true;
    screen.builtin_stands_in = true;
    CHECK(first_trouble(signs, kNoOwnTrouble) == Trouble::None);  // the page has its own notice for it
    CHECK(text_of(first_trouble(signs, screen)) == "Built-in sensor in use");
}

TEST_CASE("MQTT is no trouble while it is not in use") {
    CHECK(first_trouble(kQuiet, kNoOwnTrouble) == Trouble::None);
    CHECK(text_of(Trouble::None).empty());
}

TEST_CASE("the line in words: the number and the names of the faults, the reason of MQTT, and nothing else") {
    const ot3::BoilerFaults all(0xFF);
    const TroubleDetails details{.fault_code = 255, .faults = all.text(), .mqtt_error = "Connection refused"};
    CHECK(TroubleLine(Trouble::BoilerFault, details).text() ==
          "Boiler error 255 (service required, low water pressure, gas/flame fault, air pressure fault, water "
          "over-temp)");
    CHECK(TroubleLine(Trouble::Mqtt, details).text() == "MQTT error: Connection refused");
    CHECK(TroubleLine(Trouble::BoilerLost, details).text() == "OT conn loss");
    CHECK(TroubleLine(Trouble::Storage, details).text() == "Storage error");
    CHECK(TroubleLine(Trouble::None, details).text().empty());
    CHECK(TroubleLine().text().empty());
}

TEST_CASE("a reason of MQTT that is too long is cut off") {
    const std::string reason(200, 'x');
    const TroubleLine line(Trouble::Mqtt, {.fault_code = 0, .faults = {}, .mqtt_error = reason});
    CHECK(line.text() == ("MQTT error: " + reason).substr(0, 128));
}

}  // namespace
