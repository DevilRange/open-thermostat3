#pragma once

namespace ot3::hybrid {

struct CurveInput {
    float target_c;
    float outside_c;         ///< OutsideFilter::current_c
    float flow_at_design_c;  ///< learned or set
    float emitter_exponent;
};

/// Flow temperature that holds the room at the target (spec 04, 4.3). NaN if a temperature is NaN.
[[nodiscard]] float flow_curve(const CurveInput& input);

}  // namespace ot3::hybrid
