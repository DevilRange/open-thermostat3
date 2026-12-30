#pragma once

#include <cstdint>
#include <optional>

#include "ot3/controller.h"
#include "ot3/ot_link.h"
#include "ot3/settings_pass.h"

namespace ot3::test {

/// A built-in sensor that a test can disturb. As the real one, it measures when it is told to start.
class FakeBuiltin final : public control::BuiltinSensorPort {
public:
    [[nodiscard]] bool initialise() override { return connected; }
    [[nodiscard]] bool start_measurement() override {
        ++starts;
        measured_c_ = temperature_c;
        return connected && !start_fails;
    }
    [[nodiscard]] control::RawMeasurement read_measurement() override {
        ++reads;
        if (!connected) {
            return {};
        }
        const auto raw = static_cast<std::uint32_t>((measured_c_ + 50.0) / 200.0 * 1048576.0);
        return {.status = busy ? control::RawMeasurement::Status::Busy : control::RawMeasurement::Status::Done,
                .temperature_raw = raw};
    }

    bool connected = true;
    bool start_fails = false;
    bool busy = false;
    double temperature_c = 20.0;
    int starts = 0;
    int reads = 0;

private:
    double measured_c_ = 0.0;
};

class FakeHybrid final : public control::HybridPort {
public:
    [[nodiscard]] bool calibrating(std::uint32_t /*now_ms*/, bool link_lost) override {
        ++passes;
        saw_link_lost = link_lost;
        held_limit = limit_from_next_pass.has_value() ? limit_from_next_pass : held_limit;
        return calibration;
    }
    [[nodiscard]] float flow_setpoint(const control::HybridRequest& request) override {
        last_request = request;
        return flow_c;
    }
    [[nodiscard]] bool calibration_active() const override { return calibration; }
    [[nodiscard]] float calibration_flow() const override { return calibration_flow_c; }
    [[nodiscard]] hybrid::ModulationLimit modulation_limit(const hybrid::ModulationLimit& wanted) override {
        return held_limit.value_or(wanted);
    }
    [[nodiscard]] bool uses_outside() const override { return outside_used; }
    [[nodiscard]] bool heating_limited() const override { return limited; }
    [[nodiscard]] float trim() const override { return trim_k; }
    void restore_trim(float restored_k) override { trim_k = restored_k; }

    bool calibration = false;
    float calibration_flow_c = 65.0F;
    std::optional<hybrid::ModulationLimit> held_limit;
    std::optional<hybrid::ModulationLimit> limit_from_next_pass;  ///< becomes `held_limit` in the control pass
    bool outside_used = false;
    bool limited = false;
    float flow_c = kIdleFlowC;
    float trim_k = 0.0F;
    int passes = 0;
    bool saw_link_lost = false;
    std::optional<control::HybridRequest> last_request;
};

/// Settings pass and control pass, called once a second as on the device. Of the link only the part that decides when a
/// pass is due and what the target is; the rest of it is what the test says.
class ControlRig {
public:
    explicit ControlRig(const Deviations& deviations = {}, std::uint32_t start_ms = 5000)
        : now_ms(start_ms), sensors(deviations), controller(deviations), timing(link::make_link(start_ms, deviations)) {
        controller.use_burner_diary(&burner_diary);
    }
    ControlRig(const ControlRig&) = delete;  // the controller points to the diary

    void change_settings() { settings_changed_ = true; }

    void pass(std::uint32_t step_ms = 1000) {
        now_ms += step_ms;
        (void)sensors.run(now_ms, settings, settings_changed_, readings, builtin);
        settings_changed_ = false;
        const control::Orders& orders = sensors.orders();
        if (orders.revision != revision_) {
            revision_ = orders.revision;
            controller.take_over(orders);
        }
        const link::PassInput input{.own_setpoint_c = orders.heating.room_setpoint_c, .room_known = orders.room.valid};
        const bool due = link::begin_pass(timing, now_ms, input) != link::ControlWork::None;
        link_state.room_target_c = timing.room_target.target_c();
        if (due) {
            controller.run(now_ms, orders, link_state, hybrid);
        }
    }
    void passes(int count, std::uint32_t step_ms = 1000) {
        for (int i = 0; i < count; ++i) {
            pass(step_ms);
        }
    }
    /// Passes with a pushed room temperature in each of them.
    void passes_with_room(int count, float room_c) {
        for (int i = 0; i < count; ++i) {
            push_room(room_c);
            pass();
        }
    }
    void push_room(float room_c) { (void)sensors.pushed_room().push(now_ms, room_c); }

    /// The bits of ID 0.
    [[nodiscard]] Requests requests() const {
        link::BoilerModel boiler;
        boiler.cooling_supported = link_state.cooling_supported;
        return link::grant(controller.requests(hybrid), boiler, link_state.lost);
    }
    [[nodiscard]] std::uint32_t last_control_ms() const { return timing.last_control_ms; }
    [[nodiscard]] const control::RoomState& room() const { return sensors.orders().room; }

    std::uint32_t now_ms;
    control::ControlSettings settings;
    control::SourceReadings readings;
    control::LinkState link_state;
    FakeBuiltin builtin;
    FakeHybrid hybrid;
    control::SettingsPass sensors;
    control::BurnerDiary burner_diary;
    control::Controller controller;
    link::OpenThermLink timing;

private:
    std::uint32_t revision_ = 0;
    bool settings_changed_ = true;
};

}  // namespace ot3::test
