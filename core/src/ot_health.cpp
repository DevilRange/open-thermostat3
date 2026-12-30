#include "ot3/ot_health.h"

#include <algorithm>
#include <cmath>

#include "ot3/elapsed.h"
#include "ot3/ot_data_id.h"

namespace ot3::link {

namespace {

constexpr std::uint32_t kHourMs = 3'600'000;

constexpr float kZeroReturnC = 0.5F;
constexpr float kMinFlowC = 1.0F;
constexpr float kMirrorK = 0.5F;
constexpr std::uint32_t kMinReturnSamples = 60;
constexpr std::uint32_t kBadTenths = 9;
constexpr std::uint32_t kTenths = 10;

constexpr float kMinOutsideC = -40.0F;
constexpr float kMaxOutsideC = 50.0F;
constexpr float kSteadyK = 0.1F;
constexpr std::uint32_t kMinOutsideSamples = 20;

constexpr std::uint8_t kFlameRisesWithoutCount = 5;

constexpr unsigned kFullModulationPercent = 100;
constexpr unsigned kModulationMarginPercent = 5;
constexpr std::uint8_t kIgnoredPasses = 5;

constexpr std::uint8_t kHeatPumpMaxFlowC = 60;

bool is_mostly(std::uint32_t bad, std::uint32_t samples) {
    return bad * kTenths >= samples * kBadTenths;
}

}  // namespace

void HealthCheck::run(std::uint32_t now_ms, const BoilerModel& boiler, std::uint8_t modulation_limit_percent,
                      bool calibrating, CapabilityMap& capabilities) {
    const bool heating = boiler.flame && boiler.ch_active && !boiler.dhw_active;
    if (heating && !capabilities.is_unsupported(data_id::kReturnTemperature)) {
        sample_return(boiler);
    }
    if (capabilities.state(data_id::kOutsideTemperature) == Capability::Supported) {
        sample_outside(boiler.outside_c.value);
    }
    if (heating && !was_heating_) {
        count_flame_rise(boiler.burner_starts);
    }
    was_heating_ = heating;
    if (boiler.modulation_percent <= kFullModulationPercent || !impossible_modulation_proves_nothing_) {
        judge_modulation(!calibrating && heating && modulation_limit_percent < kFullModulationPercent &&
                         boiler.modulation_percent > modulation_limit_percent + kModulationMarginPercent);
    }
    counters_.heat_pump_likely =
        boiler.cooling_supported || (boiler.ch_upper_c != 0 && boiler.ch_upper_c <= kHeatPumpMaxFlowC);

    if (!hour_start_ms_.has_value()) {
        hour_start_ms_ = now_ms;  // the samples of this first pass count
    } else if (has_elapsed(now_ms, *hour_start_ms_, kHourMs)) {
        judge_hour(capabilities);
        start_hour(now_ms);
    }
}

void HealthCheck::sample_return(const BoilerModel& boiler) {
    ++counters_.return_samples;
    if (boiler.return_c.value <= kZeroReturnC) {
        ++counters_.return_zero;
    } else if (boiler.flow_c.value > kMinFlowC && std::fabs(boiler.return_c.value - boiler.flow_c.value) < kMirrorK) {
        ++counters_.return_mirror;
    }
}

void HealthCheck::sample_outside(float outside_c) {
    if (outside_c > kMinOutsideC && outside_c < kMaxOutsideC) {
        ++counters_.outside_samples;
        outside_min_c_ = std::min(outside_min_c_, outside_c);
        outside_max_c_ = std::max(outside_max_c_, outside_c);
    }
}

void HealthCheck::count_flame_rise(std::uint16_t burner_starts) {
    ++counters_.flame_rises;
    if (burner_starts != known_burner_starts_) {
        known_burner_starts_ = burner_starts;
        counters_.flame_rises = 0;
    }
}

void HealthCheck::judge_modulation(bool is_too_high) {
    std::uint8_t& count = counters_.modulation_ignored_count;
    if (!is_too_high) {
        if (count > 0) {
            --count;
        }
        return;
    }
    ++count;
    if (count == kIgnoredPasses) {
        counters_.modulation_limit_ignored = true;
    }
}

void HealthCheck::set_modulation_limit_ignored(bool ignored) {
    counters_.modulation_limit_ignored = ignored;
    if (!ignored) {
        counters_.modulation_ignored_count = 0;
    }
}

void HealthCheck::judge_hour(CapabilityMap& capabilities) const {
    if (counters_.return_samples >= kMinReturnSamples) {
        if (is_mostly(counters_.return_zero, counters_.return_samples) ||
            is_mostly(counters_.return_mirror, counters_.return_samples)) {
            capabilities.quarantine(data_id::kReturnTemperature);
        } else {
            capabilities.release(data_id::kReturnTemperature);
        }
    }
    if (counters_.outside_samples >= kMinOutsideSamples && outside_max_c_ - outside_min_c_ < kSteadyK) {
        capabilities.quarantine(data_id::kOutsideTemperature);
    }
    if (counters_.flame_rises >= kFlameRisesWithoutCount) {
        capabilities.quarantine(data_id::kBurnerStarts);
    }
}

void HealthCheck::start_hour(std::uint32_t now_ms) {
    hour_start_ms_ = now_ms;
    counters_.return_samples = 0;
    counters_.return_zero = 0;
    counters_.return_mirror = 0;
    counters_.outside_samples = 0;
    outside_min_c_ = kNoMinimumC;
    outside_max_c_ = kNoMaximumC;
}

}  // namespace ot3::link
