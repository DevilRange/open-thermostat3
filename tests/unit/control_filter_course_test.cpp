#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <random>
#include <vector>

#include "control_rig.h"
#include "original_behaviour.h"

namespace {

using namespace ot3::control;
using ot3::Deviations;
using ot3::kIdleFlowC;
using ot3::test::as_the_original;
using ot3::test::ControlRig;
using ot3::test::only;

constexpr float kNan = std::numeric_limits<float>::quiet_NaN();
constexpr float kInfinity = std::numeric_limits<float>::infinity();
constexpr float kSmallest = std::numeric_limits<float>::denorm_min();

Deviations all_but_factor_check() {
    Deviations deviations;
    deviations.filter_factor_checked = false;
    return deviations;
}

/// Everything that leaves the control pass, and the integral, which is published.
struct Outputs {
    float flow_c = 0.0F;
    float room_c = 0.0F;
    float integral_c = 0.0F;
    float hybrid_room_c = 0.0F;
    bool heating = false;
    bool cooling = false;
    bool outside_compensation = false;
    bool summer = false;
    std::uint8_t cooling_percent = 0;

    bool operator==(const Outputs&) const = default;
};

Outputs outputs(const ControlRig& rig) {
    const ot3::Requests requests = rig.requests();
    const std::optional<HybridRequest>& hybrid = rig.hybrid.last_request;
    return {.flow_c = rig.controller.flow_setpoint(),
            .room_c = rig.controller.room().value(),
            .integral_c = rig.controller.pid().integral(),
            .hybrid_room_c = hybrid.has_value() ? hybrid->room_c : 0.0F,
            .heating = requests.heating,
            .cooling = requests.cooling,
            .outside_compensation = requests.outside_compensation,
            .summer = requests.summer,
            .cooling_percent = rig.controller.cooling().level_percent()};
}

/// "The original" is our own core with its corrections off here; that this one does what the original's code does is
/// shown by the vectors in tests/parity/.
/// Two controls with the same random course of room, outside, wishes and link. Only the check of the factor differs.
class SameCourse {
public:
    SameCourse(const Deviations& without_check, const Deviations& with_check, std::uint32_t seed)
        : without_check_(without_check), with_check_(with_check), random_(seed) {
        settings_.heating.mode = HeatingMode::Heat;
        settings_.heating.pid.ki = 0.02F;
        settings_.sensors.room_source = RoomSource::Pushed;
        settings_.sensors.outside_source = OutsideSource::Boiler;
    }

    /// One second with this factor.
    void pass(float factor) {
        choose_next();
        settings_.heating.room_filter_factor = factor;
        run();
    }
    /// The filter forgets with factor 1, the integral at its upper bound, the band in a cold room, and the cooling
    /// after its 5 minutes of rest. The last use of Hybrid is forgotten with its next one.
    void forget() {
        const ControlSettings before = settings_;
        settings_.heating.mode = HeatingMode::Heat;
        settings_.heating.room_filter_factor = 1.0F;
        settings_.heating.room_setpoint_c = 30.0F;
        link_lost_ = false;
        room_c_ = 10.0F;
        for (const Algorithm algorithm : {Algorithm::Curve, Algorithm::Hybrid, Algorithm::Pid}) {
            settings_.heating.algorithm = algorithm;
            for (int second = 0; second < 400; ++second) {
                run();
            }
        }
        settings_ = before;
    }

    [[nodiscard]] bool is_equal() const { return outputs(without_check_) == outputs(with_check_); }
    [[nodiscard]] bool room_is_equal() const { return outputs(without_check_).room_c == outputs(with_check_).room_c; }
    [[nodiscard]] Outputs with_check() const { return outputs(with_check_); }
    [[nodiscard]] std::mt19937& random() { return random_; }

private:
    [[nodiscard]] bool one_in(std::uint32_t passes) { return random_() % passes == 0; }
    [[nodiscard]] float between(float lowest, float highest) {
        return std::uniform_real_distribution<float>(lowest, highest)(random_);
    }

    void choose_next() {
        room_c_ = one_in(300) ? between(12.0F, 28.0F) : std::clamp(room_c_ + between(-0.1F, 0.1F), 12.0F, 28.0F);
        if (one_in(100)) {
            settings_.heating.room_setpoint_c = room_c_ + between(-1.5F, 1.5F);
        }
        if (one_in(150)) {
            settings_.heating.algorithm = static_cast<Algorithm>(random_() % 4);
        }
        if (one_in(600)) {
            settings_.heating.mode = one_in(2) ? HeatingMode::Cool : HeatingMode::Heat;
        }
        if (one_in(300)) {
            outside_c_ = between(-10.0F, 20.0F);
        }
        link_lost_ = link_lost_ ? !one_in(30) : one_in(1000);
    }

    void run() {
        for (ControlRig* rig : {&without_check_, &with_check_}) {
            rig->settings = settings_;
            rig->change_settings();
            rig->readings.boiler = {.value_c = outside_c_, .valid = true, .usable = true, .has_sensor = true};
            rig->link_state.lost = link_lost_;
            rig->link_state.cooling_supported = true;
            rig->hybrid.flow_c = settings_.heating.mode == HeatingMode::Heat ? 40.0F : kIdleFlowC;
            rig->passes_with_room(1, room_c_);
        }
    }

    ControlRig without_check_;
    ControlRig with_check_;
    std::mt19937 random_;
    ControlSettings settings_;
    float room_c_ = 20.0F;
    float outside_c_ = 5.0F;
    bool link_lost_ = false;
};

float usable_factor(std::mt19937& random) {
    const float limits[] = {kSmallest, defaults::kRoomFilterFactor, std::nextafter(1.0F, 0.0F), 1.0F};
    return random() % 3 == 0 ? limits[random() % std::size(limits)]
                             : static_cast<float>(1 + (random() % 1000)) / 1000.0F;
}

/// Every output has to be equal in each of these seconds.
void check_equal(SameCourse& course, int passes) {
    float factor = defaults::kRoomFilterFactor;
    for (int pass = 0; pass < passes; ++pass) {
        CAPTURE(pass);
        CAPTURE(factor);
        factor = course.random()() % 40 == 0 ? usable_factor(course.random()) : factor;
        course.pass(factor);
        REQUIRE(course.is_equal());
    }
}

struct Comparison {
    Deviations without_check;
    Deviations with_check;
    std::vector<float> unusable;
};

std::vector<Comparison> comparisons() {
    // With the correction off a room value that is not a number stays, so there is no "afterwards" for these.
    return {{as_the_original(), only(&Deviations::filter_factor_checked), {0.0F, -0.5F, 1.5F, 2.0F, 2.5F}},
            {all_but_factor_check(), {}, {0.0F, -0.5F, 1.5F, 2.0F, 2.5F, kNan, kInfinity, -kInfinity}}};
}

TEST_CASE("B85, side effects: no difference in any output while the factors are usable") {
    for (const Comparison& comparison : comparisons()) {
        for (std::uint32_t seed = 0; seed < 4; ++seed) {
            CAPTURE(seed);
            SameCourse course(comparison.without_check, comparison.with_check, seed);
            check_equal(course, 20'000);
        }
    }
}

TEST_CASE("B85, side effects: the first difference is at the unusable factor, and none is left afterwards") {
    for (const Comparison& comparison : comparisons()) {
        SameCourse course(comparison.without_check, comparison.with_check, 85);
        for (const float unusable : comparison.unusable) {
            CAPTURE(unusable);
            check_equal(course, 1000);
            course.pass(unusable);
            REQUIRE_FALSE(course.room_is_equal());
            for (int pass = 0; pass < 20; ++pass) {
                course.pass(unusable);
                REQUIRE(std::isfinite(course.with_check().room_c));
            }
            course.forget();
            REQUIRE(course.is_equal());
        }
        check_equal(course, 5000);
    }
}

TEST_CASE("B85, side effects: the comparison reaches heating, cooling and pauses of each kind") {
    SameCourse course(as_the_original(), only(&Deviations::filter_factor_checked), 1);
    int heating = 0;
    int cooling = 0;
    int neither = 0;
    for (int pass = 0; pass < 20'000; ++pass) {
        course.pass(defaults::kRoomFilterFactor);
        const Outputs now = course.with_check();
        heating += now.heating ? 1 : 0;
        cooling += now.cooling ? 1 : 0;
        neither += now.heating || now.cooling ? 0 : 1;
    }
    CHECK(heating > 1000);
    CHECK(cooling > 1000);
    CHECK(neither > 1000);
}

}  // namespace
