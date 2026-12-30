// Vectors of specs/vectors/02-responses.json and 02-capability.json: what answers of the boiler change.
#include <doctest/doctest.h>

#include "ot_fixture.h"

namespace ot3::test {
namespace {

constexpr std::uint32_t kStepMs = 500;
constexpr std::uint32_t kAnswerAfterMs = 100;

TEST_CASE("02-responses") {
    const json::Value vectors = load_vectors("02-responses.json");
    REQUIRE(vectors["cases"].size() == 276);
    for (const json::Value& row : vectors["cases"].items()) {
        CAPTURE(row["name"].text());
        Fixture fixture;
        fixture.now_ms += kAnswerAfterMs;
        set_states(fixture, row["state"]);
        for (const json::Value& step : row["steps"].items()) {
            CAPTURE(step["word"].text());
            const States before = snapshot(fixture);
            const link::OpenThermAnswer answer = {.word = hexadecimal(step["word"].text()),
                                                  .status = step["status"].integer<std::uint8_t>()};
            const link::AnswerResult result = link::handle_answer(fixture.link, fixture.now_ms, answer);
            if (result.ch_limits_answered) {
                fixture.control.set_limits(fixture.link);
            }
            for (const std::string& difference : compare_changes(before, snapshot(fixture), step["changes"])) {
                FAIL_CHECK(difference);
            }
            CHECK(result.accepted == flag_of(step["valid"]));
            CHECK((fixture.link.presence.last_answer_ms() == fixture.now_ms) == flag_of(step["valid"]));
            fixture.now_ms += kStepMs;
        }
    }
}

TEST_CASE("02-capability ids") {
    const json::Value vectors = load_vectors("02-capability.json");
    std::vector<int> ids;
    for (const json::Value& id : vectors["ids"].items()) {
        ids.push_back(id.integer<int>());
    }
    CHECK(ids == std::vector<int>(link::CapabilityMap::kIds.begin(), link::CapabilityMap::kIds.end()));
}

TEST_CASE("02-capability learn") {
    const json::Value vectors = load_vectors("02-capability.json");
    REQUIRE(vectors["learn"].size() == 11);
    for (const json::Value& row : vectors["learn"].items()) {
        CAPTURE(row["name"].text());
        Fixture fixture;
        set_states(fixture, row["state"]);
        for (const json::Value& step : row["steps"].items()) {
            const link::OpenThermAnswer answer = {.word = hexadecimal(step[0].text()),
                                                  .status = link::answer_status::kSuccess};
            CHECK(link::handle_answer(fixture.link, fixture.now_ms, answer).accepted);
            CHECK(capability_letters(fixture.link.capabilities) == step[1].text());
            fixture.now_ms += kStepMs;
        }
    }
}

TEST_CASE("02-capability restore") {
    const json::Value vectors = load_vectors("02-capability.json");
    REQUIRE(vectors["restore"].size() == 8);
    for (const json::Value& row : vectors["restore"].items()) {
        const link::CapabilityRecord stored = {.unsupported = row["unsupported"].integer<std::uint32_t>(),
                                               .quarantined = row["quarantined"].integer<std::uint32_t>(),
                                               .identity = row["identity"].integer<std::uint16_t>()};
        Fixture fixture;
        fixture.link.boiler.member_id = row["member_id"].integer<std::uint8_t>();
        fixture.link.boiler.product_type = row["product_type"].integer<std::uint8_t>();
        link::load_capabilities(fixture.link, stored);
        CHECK(capability_letters(fixture.link.capabilities) == row["caps"].text());

        // "packed" is what the map itself would store, so without a stored identity to fall back to.
        const link::CapabilityRecord packed = link::hourly_capability_record(fixture.link, {});
        CHECK(packed.unsupported == row["packed"][0].integer<std::uint32_t>());
        CHECK(packed.quarantined == row["packed"][1].integer<std::uint32_t>());
        CHECK(packed.identity == row["packed"][2].integer<std::uint16_t>());
    }
}

void run_health_case(const json::Value& row) {
    Fixture fixture;
    set_states(fixture, row["state"]);
    for (const json::Value& step : row["steps"].items()) {
        set_states(fixture, step["set"]);
        const States before = snapshot(fixture);
        for (int i = 0; i < step["passes"].integer<int>(); ++i) {
            fixture.link.health.run(fixture.now_ms, fixture.link.boiler, fixture.link.settings.max_modulation_percent,
                                    fixture.control.calibrating, fixture.link.capabilities);
            fixture.now_ms += step["ms_per_pass"].integer<std::uint32_t>();
        }
        for (const std::string& difference : compare_changes(before, snapshot(fixture), step["changes"])) {
            FAIL_CHECK(difference);
        }
    }
}

TEST_CASE("02-capability health") {
    const json::Value vectors = load_vectors("02-capability.json");
    REQUIRE(vectors["health"].size() == 28);
    for (const json::Value& row : vectors["health"].items()) {
        CAPTURE(row["name"].text());
        run_health_case(row);
    }
}

}  // namespace
}  // namespace ot3::test
