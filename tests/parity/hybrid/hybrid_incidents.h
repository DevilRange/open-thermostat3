#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <random>
#include <vector>

#include "hybrid_conditions.h"
#include "hybrid_world.h"

namespace ot3::test {

using hybrid::Appliance;
using hybrid::kNoValue;

class Random {
public:
    explicit Random(std::uint32_t seed) : engine_(seed) {}
    std::uint32_t below(std::uint32_t end) { return static_cast<std::uint32_t>(engine_() % end); }
    bool one_in(std::uint32_t number) { return below(number) == 0; }
    float between(float low, float high) { return low + (high - low) * static_cast<float>(below(1001)) / 1000.0F; }
    template <typename Value>
    Value one_of(std::initializer_list<Value> values) {
        return *(values.begin() + below(static_cast<std::uint32_t>(values.size())));
    }

private:
    std::mt19937 engine_;
};

using Happening = std::function<void(World&, Actions&)>;

struct Incident {
    int second;
    Happening happen;
};

inline Happening change_of_settings(Random& random) {
    const float cap = random.one_of({0.0F, 8.0F, 30.0F, 40.0F, 50.0F});
    const float curve = random.one_of({45.0F, 55.0F, 65.0F});
    const auto percent = random.one_of<std::uint8_t>({40, 60, 100});
    const bool on = random.one_in(2);
    switch (random.below(5)) {
        case 0:
            return [cap](World& w, Actions&) {
                w.settings.emitter_cap_c = cap;
                w.settings.emitter_base_c = hybrid::emitter_base(cap);
                w.algorithm.apply(w.settings);
            };
        case 1:
            return [curve](World& w, Actions& actions) {
                w.settings.flow_at_design_c = curve;
                w.algorithm.apply(w.settings);
                w.algorithm.forget_learned_flow();
                actions.curve_edited = true;
            };
        case 2:
            return [percent, on](World& w, Actions& actions) {
                w.low_power.change_limit({percent, on}, w.limit);
                actions.limit_changed = true;
            };
        case 3:
            return [on](World& w, Actions&) { w.zero_while_pulsing = on; };
        default:
            return [](World& w, Actions& actions) {
                w.algorithm.reset_learned();
                actions.reset = true;
            };
    }
}

inline Happening action_of_user(Random& random) {
    const float target = random.one_of({5.0F, 16.0F, 18.0F, 20.0F, 20.5F, 21.0F, 23.0F});
    const bool on = !random.one_in(3);
    switch (random.below(6)) {
        case 0:
        case 1:
            return [target](World& w, Actions&) { w.inputs.target_c = target; };
        case 2:
            return [on](World& w, Actions&) { w.inputs.heating_enabled = on; };
        case 3:
            return [on](World& w, Actions&) { w.other_algorithm = !on; };
        case 4:
            return [](World& w, Actions&) { (void)w.low_power.start_calibration(w.calibration, false, w.limit); };
        default:
            return change_of_settings(random);
    }
}

inline Happening event_around(Random& random) {
    const bool on = random.one_in(2);
    const float outside = random.one_of({kNoValue, -12.0F, 0.0F, 6.0F, 12.0F, 19.0F});
    const auto source = static_cast<std::uint32_t>(random.below(3));
    const float error = random.one_of({0.0F, -1.5F, 0.4F, -0.2F});
    switch (random.below(5)) {
        case 0:
        case 1:
            return [on](World& w, Actions&) { w.conditions.hot_water = on; };
        case 2:
            return [on](World& w, Actions&) { w.conditions.window_w_per_k = on ? 2'500.0F : 0.0F; };
        case 3:
            return [outside](World& w, Actions&) {
                w.inputs.outside_c = outside;
                w.conditions.outside_c = hybrid::known(outside) ? outside : w.conditions.outside_c;
            };
        default:
            return [source, error](World& w, Actions&) {
                w.inputs.room_sensor = hybrid::RoomSensorNumber(source);
                w.sensor_error_k = error;
            };
    }
}

/// Everything about a run that is random. The same for the same seed.
struct Plan {
    Plan(std::uint32_t seed, int seconds) {
        constexpr std::uint32_t kLongestQuietS = 1200;
        Random random(seed);
        settings.appliance = random.one_of({Appliance::CondensingGas, Appliance::CondensingGas, Appliance::OtherBoiler,
                                            Appliance::HeatPump, Appliance::HybridHeatPump});
        settings.min_burn_s = random.one_of<std::uint16_t>({180, 300, 600});
        settings.min_off_s = random.one_of<std::uint16_t>({120, 300, 600});
        settings.flow_at_design_c = random.one_of({45.0F, 55.0F, 70.0F});
        settings.release_degree_minutes = random.one_of({30.0F, 60.0F});
        settings.emitter_cap_c = random.one_of({0.0F, 0.0F, 30.0F, 45.0F});
        settings.emitter_base_c = hybrid::emitter_base(settings.emitter_cap_c);
        room_c = random.one_of({4.0F, 17.0F, 19.8F, 20.0F, 20.3F, 22.0F});
        first_hour = static_cast<int>(random.below(24));
        start_ms = random.one_in(4) ? 0U - 1'000'000U : random.below(1U << 31U);
        lowest_modulation = random.one_of<std::uint8_t>({15, 15, 5, 131});
        steady_flow_c = random.one_of({kNoValue, 48.0F, 55.0F});
        longest_burn_s = random.one_in(6) ? settings.min_burn_s : 0;
        // The first hours without fallback are not worth waiting for.
        outside_known = !random.one_in(3);
        for (int second = 60; second < seconds; second += 1 + static_cast<int>(random.below(kLongestQuietS))) {
            incidents.push_back({second, random.one_in(2) ? action_of_user(random) : event_around(random)});
        }
    }

    /// Before a pass: the time of day.
    void set_clock(World& world, int second) const {
        world.inputs.hour = static_cast<std::int8_t>((first_hour + second / 3600) % 24);
    }

    [[nodiscard]] World world(const hybrid::HybridDeviations& deviations) const {
        World world(settings, deviations, start_ms, room_c);
        world.house.lowest_modulation_reported = lowest_modulation;
        world.house.longest_burn_s = longest_burn_s;
        world.algorithm.restore({kNoValue, 0.0F, steady_flow_c, kNoValue, 100.0F});
        if (!outside_known) {
            world.inputs.outside_c = kNoValue;
        }
        return world;
    }

    hybrid::Settings settings;
    float room_c;
    int first_hour;
    std::uint32_t start_ms;
    std::uint8_t lowest_modulation;
    float steady_flow_c;
    int longest_burn_s;
    bool outside_known;
    std::vector<Incident> incidents;
};

}  // namespace ot3::test
