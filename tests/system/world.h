#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "boiler.h"
#include "house.h"
#include "household.h"
#include "moments.h"
#include "recent_range.h"
#include "scenario.h"
#include "sensors.h"
#include "stm32.h"
#include "thermostat_port.h"
#include "truth.h"

namespace ot3::sim {

/// Everything around one thermostat: house, weather, boiler, STM32, sensors, network, clock and people. Its course
/// depends only on the scenario and on the words that the thermostat sends.
class World {
public:
    explicit World(const Scenario& scenario);

    [[nodiscard]] bool finished() const { return now_ms_ >= scenario_.duration_ms; }

    /// Events, physics and sensors up to now. After it, input() is ready.
    void begin_tick();
    [[nodiscard]] const StepInput& input() const { return input_; }
    [[nodiscard]] bool thermostat_starts() const { return starts_now_; }
    [[nodiscard]] StartReason start_reason() const { return start_reason_; }
    [[nodiscard]] bool thermostat_runs() const { return !is_down_; }
    /// What the thermostat has sent in this tick.
    void take_uart(std::span<const std::uint8_t> bytes);
    [[nodiscard]] Truth truth() const;
    void end_tick() { now_ms_ += tick_ms_; }

    /// From now on this world has the room and the walls of `other`, which must stay alive and tick first. The sensors
    /// already read that room: a value that is rounded would tell the smallest difference.
    void live_in_house_of(const World& other) { landlord_ = &other; }

    [[nodiscard]] const Boiler& boiler() const { return boiler_; }
    [[nodiscard]] const Knobs& knobs() const { return knobs_; }

private:
    void apply_events();
    void apply(const Event& event);
    void choose_source(Knob knob);
    void take_down(StartReason reason, double seconds);
    void start_thermostat();
    void advance_physics();
    void read_clock();
    void read_settings();
    void read_sensors();
    void read_room_senders();
    void read_outside_senders();
    void read_external();
    void exchange_answers();
    void note_answer(std::uint32_t word);
    void watch_limits();
    void update_watches();
    void update_ranges();
    [[nodiscard]] SensorFault fault(Knob knob) const { return static_cast<SensorFault>(knobs_.number(knob)); }
    [[nodiscard]] SendingRules push_rules() const;
    void room_value(RoomSource source, const Reading& reading);
    void outside_value(OutsideSource source, const Reading& reading);
    [[nodiscard]] SourceTruth room_truth() const;
    [[nodiscard]] SourceTruth outside_truth() const;

    static constexpr std::size_t kRoomSources = 4;
    static constexpr std::size_t kOutsideSources = 7;

    Scenario scenario_;
    Knobs knobs_;
    std::size_t next_event_ = 0;
    std::int64_t now_ms_ = 0;
    std::int64_t tick_ms_ = 100;

    House house_;
    const World* landlord_ = nullptr;
    Boiler boiler_;
    Stm32 stm32_;
    Household household_;
    Weather weather_;
    double hour_of_day_ = 0.0;
    std::int64_t physics_ms_ = 0;

    Thermometer builtin_;
    Thermometer external_;
    Sender pushed_room_;
    Sender ble_;
    Sender pushed_outside_;
    Sender weather_service_;
    std::int64_t next_builtin_ms_ = 0;
    std::int64_t next_external_ms_ = 0;

    MomentSource moments_;
    StepInput input_;
    std::vector<std::uint8_t> from_stm32_;
    bool settings_touched_ = true;
    std::int64_t settings_ms_ = 0;

    bool is_down_ = true;
    bool first_start_ = true;
    bool starts_now_ = false;
    StartReason start_reason_ = StartReason::PowerOn;
    std::int64_t down_until_ms_ = 0;
    std::int64_t started_ms_ = 0;
    std::uint32_t counter_offset_ms_ = 0;
    std::int64_t network_since_ms_ = 0;

    std::array<SourceWatch, kRoomSources> room_watches_;
    std::array<SourceWatch, kOutsideSources> outside_watches_;
    std::int64_t room_chosen_ms_ = 0;
    std::int64_t outside_chosen_ms_ = 0;
    RecentRange room_range_;
    std::int64_t room_values_ms_ = 0;  // time in which the chosen source has sent values; the clock of room_range_
    RecentRange outside_range_;
    bool room_known_ = false;
    bool outside_known_ = false;
    bool outside_is_of_boiler_ = false;
    std::int64_t boiler_outside_ms_ = 0;  // the last time at which the chosen source was the boiler and had a value
    bool boiler_outside_seen_ = false;    // it has sent another value than 0.0; survives a restart
    int outside_unknown_count_ = 0;
    std::int64_t last_answer_ms_ = 0;
    std::int64_t link_good_since_ms_ = 0;
    double highest_flow_c_ = 0.0;
    double highest_flow_lately_c_ = 0.0;
    std::int64_t limits_ms_ = 0;
};

}  // namespace ot3::sim
