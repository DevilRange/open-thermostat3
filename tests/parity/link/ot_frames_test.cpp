// Vectors of specs/vectors/02-ot-frames.json, 02-requests.json and 02-status-flags.json: words for the boiler.
#include <doctest/doctest.h>

#include "ot3/ot_frame.h"
#include "ot_fixture.h"

namespace ot3::test {
namespace {

TEST_CASE("02-ot-frames build") {
    const json::Value vectors = load_vectors("02-ot-frames.json");
    const json::Value& rows = vectors["build"];
    REQUIRE(rows.size() == 56);
    for (const json::Value& row : rows.items()) {
        const auto type = static_cast<link::MessageType>(row[0].integer<std::uint8_t>());
        const std::uint32_t word =
            link::build_request(type, row[1].integer<std::uint8_t>(), row[2].integer<std::uint16_t>());
        CHECK_MESSAGE(word == hexadecimal(row[3].text()), row[3].text());
    }
}

TEST_CASE("02-ot-frames parse") {
    const json::Value vectors = load_vectors("02-ot-frames.json");
    const json::Value& rows = vectors["parse"];
    REQUIRE(rows.size() == 19);
    for (const json::Value& row : rows.items()) {
        CAPTURE(row["word"].text());
        const std::uint32_t word = hexadecimal(row["word"].text());
        const link::Frame frame = link::parse_word(word);
        CHECK(link::has_good_parity(word) == flag_of(row["parity_ok"]));
        CHECK(static_cast<int>(frame.type) == row["type"].integer<int>());
        CHECK(frame.data_id == row["id"].integer<int>());
        CHECK(static_cast<double>(link::from_f88(frame.data)) == number_or_nan(row["f88"]));
    }
}

TEST_CASE("02-requests") {
    const json::Value vectors = load_vectors("02-requests.json");
    REQUIRE(vectors["cases"].size() == 99);
    for (const json::Value& row : vectors["cases"].items()) {
        CAPTURE(row["word"].text());
        Fixture fixture;
        set_states(fixture, row["state"]);
        const States before = snapshot(fixture);
        const std::uint32_t word = link::build_word_for(fixture.link, row["id"].integer<std::uint8_t>(), fixture.now_ms,
                                                        fixture.control.request());
        CHECK(word == hexadecimal(row["word"].text()));
        const json::Value expected = row.has("changes") ? row["changes"] : json::parse("{}");
        for (const std::string& difference : compare_changes(before, snapshot(fixture), expected)) {
            FAIL_CHECK(difference);
        }
        if (row.has("id57_toggle_after")) {
            CHECK(fixture.link.ch_limit.is_write_turn() == flag_of(row["id57_toggle_after"]));
        }
    }
}

TEST_CASE("02-status-flags") {
    const json::Value vectors = load_vectors("02-status-flags.json");
    REQUIRE(vectors["rows"].size() == 512);
    for (const json::Value& row : vectors["rows"].items()) {
        std::vector<std::pair<std::string, json::Value>> named;
        for (std::size_t i = 0; i < row.size(); ++i) {
            named.emplace_back(vectors["columns"][i].text(), row[i]);
        }
        const json::Value state{named};
        Fixture fixture;
        fixture.control.inputs = {
            .mode = {.ch_enable = flag_of(state["ch_enable"]),
                     .manual = flag_of(state["manual"]),
                     .cooling = flag_of(state["cooling_mode"])},
            .algorithm = static_cast<control::Algorithm>(state["algorithm"].integer<std::uint8_t>()),
            .flow_c = single_or_nan(state["flow"]),
            .hybrid_call = flag_of(state["hybrid_ch"]),
            .hybrid_uses_outside = !flag_of(state["hybrid_feedback"]),
            .hybrid_heating_limited = flag_of(state["hybrid_heating_limit"]),
            .cooling_called = flag_of(state["cooling_call"]),
            .hot_water_enabled = flag_of(state["dhw_enable"]),
        };
        fixture.link.boiler.dhw_present = flag_of(state["dhw_present"]);
        fixture.link.boiler.cooling_supported = flag_of(state["cooling_supported"]);
        const std::uint32_t now_ms = fixture.now_ms + (flag_of(state["lost"]) ? 60'001U : 60'000U);
        CHECK(link::build_word_for(fixture.link, 0, now_ms, fixture.control.request()) ==
              hexadecimal(state["word"].text()));
    }
}

}  // namespace
}  // namespace ot3::test
