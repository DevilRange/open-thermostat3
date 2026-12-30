#include "sensors.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace ot3::sim {

namespace {

constexpr std::int64_t kFlapMs = 5 * kMinuteMs;
constexpr std::uint64_t kOneInSpikes = 20;
constexpr double kPercent = 100.0;
constexpr float kFarTooWarmK = 15.0F;
// Separate chance for loss, delay and spikes: other indices of the same stream, beyond any time of a run.
constexpr std::int64_t kLossIndex = std::int64_t{1} << 50;
constexpr std::int64_t kDelayIndex = std::int64_t{2} << 50;
constexpr std::int64_t kSpikeIndex = std::int64_t{3} << 50;

}  // namespace

bool is_nonsense(float value_c) {
    constexpr float kLowestC = -40.0F;
    constexpr float kHighestC = 85.0F;
    return !(value_c >= kLowestC && value_c <= kHighestC);
}

float Thermometer::measure(std::int64_t now_ms, double true_c) const {
    const double measured = true_c + quality_.noise_k * random_error(seed_, stream_, now_ms);
    return static_cast<float>(std::round(measured / quality_.step_k) * quality_.step_k);
}

Reading Thermometer::spiky(std::int64_t now_ms, float measured_c) const {
    const std::uint64_t bits = random_bits(seed_, stream_, kSpikeIndex + now_ms);
    if (bits % kOneInSpikes != 0) {
        return {.value_c = measured_c, .is_wrong = false};
    }
    const std::array<float, 4> wrong{85.0F, 0.0F, -40.0F, measured_c + kFarTooWarmK};
    return {.value_c = wrong.at(bits / kOneInSpikes % wrong.size()), .is_wrong = true};
}

std::optional<Reading> Thermometer::read(std::int64_t now_ms, double true_c, SensorFault fault) {
    const float measured_c = measure(now_ms, true_c);
    switch (fault) {
        case SensorFault::Silent:
            return std::nullopt;
        case SensorFault::Frozen:
            last_c_ = last_c_.value_or(measured_c);
            return Reading{.value_c = *last_c_};
        case SensorFault::Spikes:
            return spiky(now_ms, measured_c);
        case SensorFault::Nonsense: {
            const std::array<float, 5> values{measured_c, 3.4e38F, -3.4e38F, 200.0F, -127.0F};
            const float value_c = values.at(static_cast<std::size_t>(now_ms / kMinuteMs / 2) % values.size());
            return Reading{.value_c = value_c, .is_wrong = is_nonsense(value_c)};
        }
        case SensorFault::Zero:
            return Reading{.value_c = 0.0F, .is_wrong = true};
        case SensorFault::Flaps:
            if (now_ms / kFlapMs % 2 != 0) {
                return std::nullopt;
            }
            break;
        case SensorFault::None:
            break;
    }
    last_c_ = measured_c;
    return Reading{.value_c = measured_c};
}

std::optional<Reading> Sender::poll(std::int64_t now_ms, double true_c, SensorFault fault, const SendingRules& rules) {
    if (now_ms >= next_ms_) {
        next_ms_ = now_ms + rules.period_ms;
        const bool lost = random_unit(seed_, stream_, kLossIndex + now_ms) * kPercent < rules.loss_percent;
        const double delay = random_unit(seed_, stream_, kDelayIndex + now_ms);
        under_way_ = lost ? std::nullopt : thermometer_.read(now_ms, true_c, fault);
        arrives_ms_ = now_ms + std::llround(delay * static_cast<double>(rules.longest_delay_ms));
    }
    if (!under_way_ || now_ms < arrives_ms_) {
        return std::nullopt;
    }
    const std::optional<Reading> arrived = under_way_;
    under_way_.reset();
    return arrived;
}

}  // namespace ot3::sim
