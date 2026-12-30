// The whole control core against the recorded original, with every deviation off.
#include "control_bench.h"
#include "control_runs.h"
#include "original_behaviour.h"

namespace {

using ot3::json::Value;
using ot3::test::as_the_original;
using ot3::test::Comparison;

TEST_CASE("01-loop.json") {
    Comparison comparison;
    const Value vectors = ot3::test::load_vectors("01-loop.json");
    for (const Value& sequence : vectors["sequences"].items()) {
        ot3::test::run_passes(sequence, as_the_original(), comparison);
    }
    comparison.finish(98140);
}

TEST_CASE("01-scenarios.json") {
    Comparison comparison;
    const Value vectors = ot3::test::load_vectors("01-scenarios.json");
    for (const Value& sequence : vectors["sequences"].items()) {
        ot3::test::run_passes(sequence, as_the_original(), comparison);
    }
    comparison.finish(16058);
}

TEST_CASE("01-longruns.json") {
    Comparison comparison;
    const Value vectors = ot3::test::load_vectors("01-longruns.json");
    for (const Value& sequence : vectors["sequences"].items()) {
        ot3::test::run_long(sequence, as_the_original(), comparison);
    }
    comparison.finish(955);
}

TEST_CASE("01-cooling.json") {
    Comparison comparison;
    const Value vectors = ot3::test::load_vectors("01-cooling.json");
    for (const Value& sequence : vectors["sequences"].items()) {
        ot3::test::run_cooling(sequence, as_the_original(), comparison);
    }
    comparison.finish(5345);
}

TEST_CASE("01-modes.json") {
    Comparison comparison;
    ot3::test::run_modes(ot3::test::load_vectors("01-modes.json")["rows"], as_the_original(), comparison);
    comparison.finish(1152);
}

}  // namespace
