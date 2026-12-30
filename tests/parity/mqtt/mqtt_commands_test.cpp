// 03-mqtt.json, *commands*: what every command of Home Assistant changes in the settings, and what it does not.
#include "ot3/mqtt_commands.h"

#include <doctest/doctest.h>

#include <memory>
#include <string>

#include "mqtt_bench.h"

namespace {

using namespace ot3;
using ot3::json::Value;

TEST_CASE("03-mqtt.json: commands") {
    const Value& rows = ot3::test::mqtt_vectors()["commands"];
    REQUIRE(rows.size() == 85);  // the first one has the names of the columns
    ot3::test::JsonComparison comparison;
    int changed = 0;
    for (std::size_t row = 1; row < rows.size(); ++row) {
        const std::string place = rows[row][0].text() + " " + rows[row][1].text();
        INFO(place);
        const Value& changes = rows[row][3];
        const auto settings = std::make_unique<settings::Settings>();
        ot3::test::apply(*settings, rows[row][2]);
        const auto expected = std::make_unique<settings::Settings>();
        ot3::test::apply(*expected, rows[row][2]);
        ot3::test::apply(*expected, changes);

        const std::string topic =
            "diyless_thermostat_A1B2C3D4E5F6/cmnd/things/thermostat/properties" + rows[row][0].text();
        const mqtt::Order order = mqtt::take_message(
            *settings, ot3::test::kRecipient, {topic, rows[row][1].text(), false}, {}, ot3::test::kCommandsOriginal);
        ot3::test::carry_out(order, *settings);

        CHECK((order.kind == mqtt::Order::Kind::Config) == (rows[row][0].text() == "/config"));
        for (std::size_t i = 0; i < settings::kCount; ++i) {
            const auto id = static_cast<settings::Id>(i);
            comparison.same(place + " " + std::string(settings::kTable[i].key), ot3::test::value_of(*expected, id),
                            ot3::test::value_of(*settings, id));
        }
        changed += static_cast<int>(changes.members().size());
    }
    CHECK(changed == 56);
    comparison.finish(84 * static_cast<int>(settings::kCount));
}

}  // namespace
