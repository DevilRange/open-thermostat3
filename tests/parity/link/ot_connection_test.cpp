// Vectors of specs/vectors/02-connection.json: loss of the boiler, statistics, boost, override, timing of the passes.
// The flow setpoint and the cooling request come from ControlStandIn, not from the control step of spec 01.
#include <doctest/doctest.h>

#include "ot_fixture.h"

namespace ot3::test {
namespace {

TEST_CASE("02-connection age") {
    const json::Value vectors = load_vectors("02-connection.json");
    REQUIRE(vectors["age"]["rows"].size() == 10);
    for (const json::Value& row : vectors["age"]["rows"].items()) {
        link::BoilerPresence presence(1000, false);
        if (flag_of(row[0])) {
            presence.on_answer(1000);
        }
        const std::uint32_t now_ms = 1000 + row[2].integer<std::uint32_t>();
        const bool fault = flag_of(row[1]);
        const link::Connection shown = fault ? link::Connection::Fault : link::Connection::Ok;
        CHECK(presence.connection(now_ms, fault) == (flag_of(row[3]) ? shown : link::Connection::None));
        CHECK(presence.is_lost(now_ms) == flag_of(row[4]));
    }
}

TEST_CASE("02-connection statistics") {
    const json::Value vectors = load_vectors("02-connection.json");
    REQUIRE(vectors["statistics"]["rows"].size() == 6);
    for (const json::Value& row : vectors["statistics"]["rows"].items()) {
        const link::ExchangeStatistics statistics = {.sent = row[0].integer<std::uint32_t>(),
                                                     .not_initialised = row[4].integer<std::uint32_t>(),
                                                     .parity_errors = row[1].integer<std::uint32_t>(),
                                                     .other_invalid = row[2].integer<std::uint32_t>(),
                                                     .timeouts = row[3].integer<std::uint32_t>()};
        CHECK(link::StatisticsText(statistics).text() == row[5].text());
    }
}

TEST_CASE("02-connection dhw_boost") {
    const json::Value vectors = load_vectors("02-connection.json");
    REQUIRE(vectors["dhw_boost"]["rows"].size() == 6);
    for (const json::Value& row : vectors["dhw_boost"]["rows"].items()) {
        const auto start_ms = row[0].integer<std::uint32_t>();
        const auto minutes = row[1].integer<std::uint16_t>();
        const std::uint32_t end_ms = start_ms + minutes * 60'000U;
        link::DhwBoost boost(false);
        boost.start(start_ms, minutes, 60.0F);
        CHECK(boost.end_ms() == row[2].integer<std::uint32_t>());
        CHECK(boost.is_active(start_ms) == flag_of(row[3]));
        CHECK(boost.is_active(end_ms - 1) == flag_of(row[4]));
        CHECK(boost.is_active(end_ms) == flag_of(row[5]));
        CHECK(boost.is_active(end_ms + 1) == flag_of(row[6]));
    }
}

void run_steps(const json::Value& row) {
    Fixture fixture;
    fixture.control.inputs.mode.manual = true;
    fixture.control.manual_setpoint_c = 40.0F;
    set_states(fixture, row["state"]);
    for (const json::Value& step : row["steps"].items()) {
        fixture.now_ms += step["advance_ms"].integer<std::uint32_t>();
        CAPTURE(fixture.now_ms);
        set_states(fixture, step["set"]);
        const States before = snapshot(fixture);
        const link::PassResult result = fixture.pass(single_or_nan(step["room_sp"]), single_or_nan(step["room"]));
        States after = snapshot(fixture);
        after["hp_likely"] =
            before.at("hp_likely");  // this file leaves out the health check; 02-capability.json has it
        for (const std::string& difference : compare_changes(before, after, step["changes"])) {
            FAIL_CHECK(difference);
        }
        CHECK(result.sent.has_value() == (step["sends"].size() == 1));
        if (result.sent.has_value() && step["sends"].size() == 1) {
            CHECK(result.sent->word == hexadecimal(step["sends"][0].text()));
        }
    }
}

TEST_CASE("02-connection override, control, cooling") {
    const json::Value vectors = load_vectors("02-connection.json");
    std::size_t steps = 0;
    for (const char* const group : {"override", "control", "cooling"}) {
        for (const json::Value& row : vectors[group].items()) {
            CAPTURE(row["name"].text());
            run_steps(row);
            steps += row["steps"].size();
        }
    }
    CHECK(vectors["override"].size() == 5);
    CHECK(vectors["control"].size() == 3);
    CHECK(vectors["cooling"].size() == 2);
    CHECK(steps == 55);
}

TEST_CASE("02-connection lost") {
    const json::Value vectors = load_vectors("02-connection.json");
    REQUIRE(vectors["lost"]["rows"].size() == 123);
    for (const json::Value& row : vectors["lost"]["rows"].items()) {
        Fixture fixture;
        control::RequestInputs& inputs = fixture.control.inputs;
        inputs.algorithm = static_cast<control::Algorithm>(row[0].integer<std::uint8_t>());
        inputs.mode.manual = flag_of(row[1]);
        inputs.mode.ch_enable = flag_of(row[2]);
        inputs.hybrid_uses_outside = true;
        inputs.flow_c = 45.0F;
        fixture.control.manual_setpoint_c = 40.0F;
        fixture.control.calibrating = flag_of(row[3]);
        fixture.now_ms += flag_of(row[4]) ? 60'001U : 60'000U;
        (void)fixture.pass(21.0F, single_or_nan(row[5]));
        CHECK(static_cast<double>(inputs.flow_c) == number_or_nan(row[6]));
        CHECK(link::build_word_for(fixture.link, 0, fixture.now_ms, fixture.control.request()) ==
              hexadecimal(row[7].text()));
    }
}

}  // namespace
}  // namespace ot3::test
