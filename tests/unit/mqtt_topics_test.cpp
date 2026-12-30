#include "ot3/mqtt_topics.h"

#include <doctest/doctest.h>

#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace ot3::mqtt;

const DeviceId kId{MacAddress{0x0A, 0xFF, 0x00, 0x12, 0x9B, 0xC4}};

TEST_CASE("the ID has upper-case digits and leading zeros") {
    CHECK(kId.text() == "0AFF00129BC4");
    CHECK(kId.client_id() == "0A:FF:00:12:9B:C4");
}

TEST_CASE("topics with the ID") {
    const Topics topics(kId, true);
    CHECK(topics.base().view() == "diyless_thermostat_0AFF00129BC4");
    CHECK(topics.state().view() == "diyless_thermostat_0AFF00129BC4/stat/things/thermostat/properties");
    CHECK(topics.schedule().view() == "diyless_thermostat_0AFF00129BC4/stat/things/thermostat/properties/schedule");
    CHECK(topics.availability().view() == "diyless_thermostat_0AFF00129BC4/avail");
    CHECK(topics.opentherm_log().view() == "diyless_thermostat_0AFF00129BC4/otlog");
    CHECK(topics.command("mode").view() == "diyless_thermostat_0AFF00129BC4/cmnd/things/thermostat/properties/mode");
    CHECK(topics.all_commands().view() == "diyless_thermostat_0AFF00129BC4/cmnd/#");
    CHECK(topics.integral().view() == "diyless_thermostat_0AFF00129BC4/iterm");
}

TEST_CASE("without unique topics only the integral keeps the ID") {
    const Topics topics(kId, false);
    CHECK(topics.base().view() == "diyless_thermostat");
    CHECK(topics.state().view() == "diyless_thermostat/stat/things/thermostat/properties");
    CHECK(topics.all_commands().view() == "diyless_thermostat/cmnd/#");
    CHECK(topics.integral().view() == "diyless_thermostat_0AFF00129BC4/iterm");
}

TEST_CASE("every command is understood on the topics that are listened to, and on no others") {
    const std::vector<std::pair<std::string, Incoming>> commands = {
        {"mode", Incoming::HeatingMode},
        {"mode_manual", Incoming::ManualMode},
        {"targetTemperature", Incoming::RoomSetpoint},
        {"targetTemperature_manual", Incoming::ManualSetpoint},
        {"DHWMode", Incoming::HotWaterMode},
        {"DHWSetpoint", Incoming::HotWaterSetpoint},
        {"chmax", Incoming::ChMax},
        {"max_modulation", Incoming::MaxModulation},
        {"tempSource", Incoming::RoomSource},
        {"temperature", Incoming::RoomTemperature},
        {"outside_temperature", Incoming::OutsideTemperature},
        {"schedule", Incoming::Schedule},
        {"config", Incoming::Config},
        {"btnDisplayOn", Incoming::DisplayOn},
        {"btnDisplayDimOn", Incoming::DisplayDim},
        {"btnDisplayOff", Incoming::DisplayOff},
    };
    for (const auto& [name, meaning] : commands) {
        INFO(name);
        for (const bool with_id : {true, false}) {
            const Topic topic = Topics(kId, with_id).command(name);
            const bool is_outside = name == "outside_temperature";
            const bool is_schedule = name == "schedule";
            const Listening only_this{.with_id = with_id != (is_outside || is_schedule),
                                      .outside_with_id = with_id == is_outside,
                                      .schedule_with_id = with_id == is_schedule};
            const Listening all_others{.with_id = !only_this.with_id,
                                       .outside_with_id = !only_this.outside_with_id,
                                       .schedule_with_id = !only_this.schedule_with_id};
            CHECK(read_topic(topic.view(), kId, only_this) == meaning);
            CHECK(read_topic(topic.view(), kId, all_others) == std::nullopt);
        }
    }
    for (const bool with_id : {true, false}) {
        CHECK(read_topic("diyless_thermostat_0AFF00129BC4/iterm", kId, {with_id, with_id, with_id}) ==
              Incoming::Integral);
    }
}

TEST_CASE("other topics mean nothing") {
    for (const std::string topic : {
             "",
             "diyless_thermostat",
             "other/cmnd/things/thermostat/properties/mode",
             "diyless_thermostat/iterm",
             "diyless_thermostat_",
             "diyless_thermostat_0AFF00129BC5/cmnd/things/thermostat/properties/mode",
             "diyless_thermostat_0AFF00129BC5/iterm",
             "diyless_thermostat_0AFF00129BC4/iterm/x",
             "diyless_thermostat_0AFF00129BC4/stat/things/thermostat/properties",
             "diyless_thermostat/cmnd/mode",
             "diyless_thermostat/cmnd/things/thermostat/properties",
             "diyless_thermostat/cmnd/things/thermostat/properties/",
             "diyless_thermostat/cmnd/things/thermostat/properties/Mode",
             "diyless_thermostat/cmnd/things/thermostat/properties/mode/x",
         }) {
        INFO(topic);
        CHECK(read_topic(topic, kId, {true, true, true}) == std::nullopt);
        CHECK(read_topic(topic, kId, {false, false, false}) == std::nullopt);
    }
}

}  // namespace
