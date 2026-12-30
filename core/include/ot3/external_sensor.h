#pragma once

#include <cstdint>
#include <optional>

#include "ot3/deviations.h"
#include "ot3/fallback_limits.h"
#include "ot3/sensor_rules.h"

namespace ot3::control {

/// The settings `sensorFaultChangeThreshold` and `sensorFaultCountIgnore`.
struct FaultRules {
    float largest_change_k = 0.0F;     ///< a larger change is a fault; 0 = no check
    std::uint8_t tolerated_count = 0;  ///< so many faults in a row are ignored, the next one is a failure
};

/// The 1-Wire sensor behind the STM32 (spec 01, 4.2). It can be room and outside source at the same time.
class ExternalSensor {
public:
    explicit ExternalSensor(const Deviations& deviations)
        : deviations_(deviations), freshness_(fallback::kWiredSensorLimitMs) {}

    /// Acts from the next report on, as do the fault rules.
    void set_offset(float offset_k) { offset_k_ = offset_k; }
    void set_fault_rules(const FaultRules& rules) { rules_ = rules; }
    /// It has become the room source.
    void chosen() { freshness_.source_chosen(); }
    /// Temperature from a status message of the STM32, unchecked.
    void report(std::uint32_t now_ms, float temperature_c);
    /// To be called in every settings pass, chosen or not.
    void update(std::uint32_t now_ms) { freshness_.update(now_ms); }

    [[nodiscard]] SensorReading reading() const;
    /// Since the last plausible report, see Freshness::age_ms().
    [[nodiscard]] std::optional<std::uint32_t> age_ms(std::uint32_t now_ms) const { return freshness_.age_ms(now_ms); }
    [[nodiscard]] float offset() const { return offset_k_; }

private:
    enum class State : std::uint8_t { Silent, Good, Implausible, Jumping };

    [[nodiscard]] bool is_power_on_value(float temperature_c) const;
    /// True if this plausible report is too far from the one before it.
    [[nodiscard]] bool is_jump(float temperature_c) const;
    void count_jump();

    Deviations deviations_;
    Freshness freshness_;
    FaultRules rules_;
    State state_ = State::Silent;
    std::uint8_t jumps_ = 0;        // in a row
    float last_report_c_ = 0.0F;    // the last plausible one, accepted or not, without offset
    float last_accepted_c_ = 0.0F;  // without offset
    float offset_k_ = 0.0F;
    float value_c_ = 0.0F;
    bool has_value_ = false;
};

}  // namespace ot3::control
