#pragma once

#include <cstdint>
#include <optional>

#include "ot3/ot_boiler.h"
#include "ot3/ot_capability.h"

namespace ot3::link {

/// Counters and findings of the health check, as shown on the diagnostics page.
struct HealthCounters {
    std::uint32_t return_samples = 0;
    std::uint32_t return_zero = 0;
    std::uint32_t return_mirror = 0;  ///< return temperature equal to the flow temperature
    std::uint32_t outside_samples = 0;
    std::uint8_t flame_rises = 0;               ///< burner starts seen since ID 116 changed; wraps, as in the original
    std::uint8_t modulation_ignored_count = 0;  ///< passes above the limit; wraps, as in the original
    bool modulation_limit_ignored = false;      ///< the boiler does not obey ID 14, see set_modulation_limit_ignored()
    bool heat_pump_likely = false;
};

/// Watches whether the boiler's values are believable (spec 02, 4.7 "Health check").
class HealthCheck {
public:
    explicit HealthCheck(bool impossible_modulation_proves_nothing)
        : impossible_modulation_proves_nothing_(impossible_modulation_proves_nothing) {}

    /// At the start of each control pass. `modulation_limit_percent` is what we send with ID 14.
    void run(std::uint32_t now_ms, const BoilerModel& boiler, std::uint8_t modulation_limit_percent, bool calibrating,
             CapabilityMap& capabilities);

    /// True if somebody else has found out that the boiler does not obey ID 14: it stays so until a restart. False
    /// forgets what was found and counted.
    void set_modulation_limit_ignored(bool ignored);

    [[nodiscard]] const HealthCounters& counters() const { return counters_; }

private:
    void sample_return(const BoilerModel& boiler);
    void sample_outside(float outside_c);
    void count_flame_rise(std::uint16_t burner_starts);
    void judge_modulation(bool is_too_high);
    void judge_hour(CapabilityMap& capabilities) const;
    void start_hour(std::uint32_t now_ms);

    bool impossible_modulation_proves_nothing_;
    HealthCounters counters_;
    std::optional<std::uint32_t> hour_start_ms_;
    // Start values of the hour: every real temperature is below the minimum and above the maximum.
    static constexpr float kNoMinimumC = 999.0F;
    static constexpr float kNoMaximumC = -999.0F;

    float outside_min_c_ = kNoMinimumC;
    float outside_max_c_ = kNoMaximumC;
    std::uint16_t known_burner_starts_ = 0;
    bool was_heating_ = false;
};

}  // namespace ot3::link
