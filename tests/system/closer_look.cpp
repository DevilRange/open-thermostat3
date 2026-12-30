#include "closer_look.h"

namespace ot3::sim {

namespace {

void print_line(std::ostream& out, const Truth& truth, const ThermostatState& state) {
    out << truth.now_ms / kSecondMs << " " << truth.air_c << " " << state.room_c << " "
        << truth.settings.room_setpoint_c << " " << truth.outside_c << " " << state.outside_c << " " << truth.water_c
        << " " << truth.flame << " " << state.heating << " " << state.flow_setpoint_c << " " << state.integral_c << " "
        << state.link_lost << " " << state.room_failed << " " << static_cast<int>(state.hybrid_phase) << " "
        << state.locked_out << " " << state.window_open << " " << state.hybrid.trim_k << " "
        << state.hybrid.design_flow_c << " " << state.hybrid.assist_k << " " << state.hybrid.outside_short_c << " "
        << state.hybrid.outside_long_c << " " << state.hybrid.on_fallback << "\n";
}

}  // namespace

void print_houses(std::ostream& out, const Trial& trial, const Variant& variant) {
    out << "house hours starts short burn_h gas_kwh cold_kh warm_kh lowest highest request_h flow_c\n";
    int number = trial.first;
    for (const Summary& s : run_side(trial, variant).households) {
        out << ++number << " " << s.hours << " " << s.burns << " " << s.short_burns << " " << s.burn_hours << " "
            << s.gas_kwh << " " << s.too_cold_kh << " " << s.too_warm_kh << " " << s.lowest_room_c << " "
            << s.highest_room_c << " " << s.heating_hours << " " << s.mean_flow_c() << "\n";
    }
}

void print_trace(std::ostream& out, const Trial& trial, const Variant& variant, const Excerpt& excerpt) {
    out << "s air room target outside_true outside water flame heating flow integral link_lost room_failed phase "
           "locked "
           "window trim design assist outside_short outside_long fallback\n";
    Simulation simulation{house_of(trial, variant, trial.first), variant.make};
    while (!simulation.finished() && simulation.truth().now_ms <= excerpt.to_s * kSecondMs) {
        simulation.tick();
        const std::int64_t now_ms = simulation.truth().now_ms;
        if (now_ms >= excerpt.from_s * kSecondMs && now_ms % (excerpt.step_s * kSecondMs) == 0) {
            print_line(out, simulation.truth(), simulation.state());
        }
    }
}

}  // namespace ot3::sim
