#pragma once

#include <cstdint>

#include "ot3/settings.h"

namespace ot3::settings {

/// What has to happen after a change of settings (spec 03a, 4.3).
struct Notice {
    bool any = false;           ///< control values are taken over; Home Assistant and the web pages get the new state
    bool mqtt_access = false;   ///< broker, port, TLS, user or password: the MQTT client connects again or stops
    bool mqtt_topics = false;   ///< other topics from now on; commands arrive on them after the next connection
    bool time_service = false;  ///< time servers or time zone
    bool design_flow = false;   ///< FlowAtDesign was moved alone: Hybrid forgets its learned curve (spec 04b, 4.1)
};

/// Tells once per change what has to happen. The schedule watches its own text (ot3::schedule).
class Watch {
public:
    /// Create it after the settings were loaded: what is in them then is no change.
    explicit Watch(const Settings& settings);

    /// Call it in every pass of the main loop. When FlowAtDesign was moved it also clears LearnFad, which counts as a
    /// change of its own and shows in the next pass. `learned_curve_given`: since the last pass somebody has written
    /// LearnFad, such as a restored backup. It belongs to the FlowAtDesign of now and stays (design decision 78).
    [[nodiscard]] Notice pass(Settings& settings, bool learned_curve_given = false);

private:
    std::uint32_t seen_revision_;
    float learned_at_design_flow_c_;  ///< small steps add up until the learned curve is cleared
};

}  // namespace ot3::settings
