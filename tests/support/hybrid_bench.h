#pragma once

#include <doctest/doctest.h>

#include <cstdint>

#include "hybrid_fixes.h"
#include "nothing_known.h"
#include "ot3/hybrid_algorithm.h"
#include "ot3/hybrid_governor.h"

namespace ot3::test {

/// About the same as a value that was computed before.
inline doctest::Approx near(float value) {
    return doctest::Approx(static_cast<double>(value));
}

// The benches behave like the original unless a test asks for fixes.

/// The governor alone, called once per second with values that a test sets. It starts in a slightly cold room with warm
/// water, a demand of 45 degC and no flame, and has the first gentle hours behind it.
struct GovernorBench {
    explicit GovernorBench(const hybrid::HybridDeviations& deviations = kHybridOriginal) : governor(deviations) {
        pass.in.now_ms = 1000;
        pass.in.target_c = 20.0F;
        pass.in.boiler.flow_c = 30.0F;
        pass.in.heating_enabled = true;
        pass.dt_s = 1.0F;
        set_error(0.5F);
        governor.set_demand_hours(100.0F);
    }

    void set_error(float error_k) {
        pass.error_k = error_k;
        pass.in.room_c = pass.in.target_c - error_k;
    }

    const hybrid::Decision& run(int seconds = 1) {
        for (int i = 0; i < seconds; ++i) {
            pass.in.now_ms = pass.in.now_ms + 1000;
            last = governor.step(pass, settings, demand_c, outside_mean_c);
        }
        return last;
    }

    /// A burn of this length, then one second without flame.
    const hybrid::Decision& burn(int seconds) {
        pass.ch_burning = true;
        run(seconds);
        pass.ch_burning = false;
        return run();
    }

    hybrid::Settings settings;
    hybrid::Governor governor;
    hybrid::Pass pass = kNoPass;
    float demand_c = 45.0F;
    float outside_mean_c = 5.0F;
    hybrid::Decision last;
};

/// The whole algorithm, called once per second. It starts with a steady 5 degC outside and a slightly cold room.
struct HybridBench {
    explicit HybridBench(const hybrid::Settings& used = {},
                         const hybrid::HybridDeviations& deviations = kHybridOriginal)
        : settings(used), algorithm(used, deviations) {
        inputs.target_c = 20.0F;
        inputs.room_c = 19.8F;
        inputs.outside_c = 5.0F;
        inputs.boiler.flow_c = 30.0F;
        inputs.boiler.return_c = 25.0F;
        inputs.heating_enabled = true;
    }

    const hybrid::Result& run(int seconds = 1) {
        for (int i = 0; i < seconds; ++i) {
            inputs.now_ms = inputs.now_ms + 1000;
            algorithm.step(inputs);
        }
        return algorithm.result();
    }

    hybrid::Settings settings;
    hybrid::Algorithm algorithm;
    hybrid::Inputs inputs = kNoInputs;
};

}  // namespace ot3::test
