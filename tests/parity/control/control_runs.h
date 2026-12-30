#pragma once

#include "control_vectors.h"
#include "json.h"
#include "ot3/deviations.h"

namespace ot3::test {

/// Runs a sequence of a vector file with the given deviations and compares every recorded value.
void run_passes(const json::Value& sequence, const Deviations& deviations, Comparison& comparison);
void run_long(const json::Value& sequence, const Deviations& deviations, Comparison& comparison);
void run_cooling(const json::Value& sequence, const Deviations& deviations, Comparison& comparison);
void run_modes(const json::Value& rows, const Deviations& deviations, Comparison& comparison);

}  // namespace ot3::test
