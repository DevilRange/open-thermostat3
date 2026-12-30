#pragma once

#include <cstdint>

namespace ot3::link {

/// A higher hot-water setpoint for a limited time (spec 02, 4.6 "DHW boost").
class DhwBoost {
public:
    explicit DhwBoost(bool ends_for_good) : ends_for_good_(ends_for_good) {}

    /// Boosts of more than 24.8 days (35791 minutes) are not active at once, as in the original. Only 60 is in use.
    void start(std::uint32_t now_ms, std::uint16_t minutes, float setpoint_c);

    /// In each pass: forgets a boost that is over (S3).
    void update(std::uint32_t now_ms);

    [[nodiscard]] bool is_active(std::uint32_t now_ms) const;
    [[nodiscard]] float temperature_c() const { return temperature_c_; }

    /// 0 = none.
    [[nodiscard]] std::uint32_t end_ms() const { return end_ms_; }

private:
    static constexpr float kDefaultC = 60.0F;

    std::uint32_t end_ms_ = 0;
    float temperature_c_ = kDefaultC;
    bool ends_for_good_;
};

}  // namespace ot3::link
