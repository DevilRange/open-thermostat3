#include "world.h"

#include <algorithm>
#include <cmath>

#include "calendar.h"

namespace ot3::sim {

namespace {

constexpr std::int64_t kPhysicsMs = 1000;
constexpr std::int64_t kStartMs = 3 * kSecondMs;  // how long the ESP32 needs for a start; not known, spec 02, 11.9
constexpr double kSecondsPerHour = 3600.0;
constexpr double kHoursPerDay = 24.0;
constexpr double kMillisecondsPerSecond = 1000.0;

double start_temperature(const Scenario& scenario) {
    Knobs knobs;
    for (const Event& event : scenario.events) {
        if (event.at_ms == 0) {
            knobs.set(event.knob, event.value);
        }
    }
    return knobs[Knob::RoomStartC];
}

/// The thermostat has kept the last value of the STM32 and of the boiler, and uses it as soon as they are chosen
/// (spec 01, 4.2 and 4.4).
void take_old_value(const SourceTruth& source, std::int64_t now_ms, bool& known, RecentRange& range) {
    if (source.has_value) {
        known = true;
        range.add(now_ms, source.value_c);
    }
}

bool is_setting(Knob knob) {
    return knob <= Knob::BurnerProtection;
}

}  // namespace

World::World(const Scenario& scenario)
    : scenario_(scenario),
      house_(start_temperature(scenario)),
      boiler_(knobs_),
      stm32_(scenario.seed),
      builtin_(scenario.seed, Stream::Builtin, {.noise_k = 0.03, .step_k = 0.01}),
      external_(scenario.seed, Stream::External, {.noise_k = 0.05, .step_k = 0.0625}),
      pushed_room_(scenario.seed, Stream::PushedRoom, {.noise_k = 0.05, .step_k = 0.1}),
      ble_(scenario.seed, Stream::Ble, {.noise_k = 0.05, .step_k = 0.01}),
      pushed_outside_(scenario.seed, Stream::PushedOutside, {.noise_k = 0.1, .step_k = 0.1}),
      weather_service_(scenario.seed, Stream::WeatherService, {.noise_k = 0.5, .step_k = 0.1}),
      moments_(scenario.seed),
      counter_offset_ms_(scenario.counter_start_ms) {}

void World::begin_tick() {
    from_stm32_.clear();
    stm32_.forget_words();
    apply_events();
    starts_now_ = is_down_ && now_ms_ >= down_until_ms_;
    if (starts_now_) {
        start_thermostat();
    }
    advance_physics();
    read_clock();
    read_settings();
    read_sensors();
    exchange_answers();
    update_watches();
    update_ranges();
    watch_limits();
    input_.now_ms = static_cast<std::uint32_t>(static_cast<std::uint64_t>(now_ms_ - started_ms_)) + counter_offset_ms_;
    input_.from_stm32 = from_stm32_;
    input_.moments =
        knobs_.is_on(Knob::OneClock) || is_down_ ? Moments{} : moments_.next(now_ms_, tick_ms_, now_ms_ - started_ms_);
}

void World::apply_events() {
    while (next_event_ < scenario_.events.size() && scenario_.events[next_event_].at_ms <= now_ms_) {
        apply(scenario_.events[next_event_]);
        ++next_event_;
    }
}

void World::apply(const Event& event) {
    const bool changed = knobs_[event.knob] != event.value;
    knobs_.set(event.knob, event.value);
    household_.take(event, knobs_);
    boiler_.take_knobs(knobs_);
    settings_touched_ = settings_touched_ || (is_setting(event.knob) && changed);
    switch (event.knob) {
        case Knob::TickMs:
            tick_ms_ = static_cast<std::int64_t>(event.value);
            break;
        case Knob::TapMinutes:
            boiler_.draw_hot_water(now_ms_ + std::llround(event.value * static_cast<double>(kMinuteMs)));
            break;
        case Knob::RestartS:
            take_down(StartReason::Restart, event.value);
            break;
        case Knob::PowerCutS:
            stm32_.reset();
            take_down(StartReason::PowerOn, event.value);
            break;
        case Knob::Network:
            network_since_ms_ = now_ms_;
            break;
        case Knob::RoomSource:
        case Knob::OutsideSource:
            if (changed) {
                choose_source(event.knob);
            }
            break;
        default:
            break;
    }
}

void World::choose_source(Knob knob) {
    // The thermostat takes no values from a source before it is chosen, except those of the STM32 and the boiler.
    const auto index = static_cast<std::size_t>(knobs_.number(knob));
    if (knob == Knob::RoomSource) {
        room_chosen_ms_ = now_ms_;
        if (static_cast<RoomSource>(index) != RoomSource::External) {
            room_watches_.at(index).restart(now_ms_);
        }
        // The room filter has stood at the last value of the old source until now, however rarely that one sends.
        room_range_.extend(room_values_ms_);
        take_old_value(room_watches_.at(index).truth(now_ms_), room_values_ms_, room_known_, room_range_);
        return;
    }
    outside_chosen_ms_ = now_ms_;
    const auto source = static_cast<OutsideSource>(index);
    const bool is_boiler = source == OutsideSource::Boiler || source == OutsideSource::BoilerDefault ||
                           source == OutsideSource::Diyless;  // see from_boiler (world_inputs.cpp)
    if (source != OutsideSource::External && !is_boiler) {
        outside_watches_.at(index).restart(now_ms_);
    }
    const std::size_t place = is_boiler ? static_cast<std::size_t>(OutsideSource::Boiler) : index;
    const SourceTruth old = outside_watches_.at(place).truth(now_ms_);
    outside_is_of_boiler_ = old.has_value ? is_boiler : outside_is_of_boiler_;
    take_old_value(old, now_ms_, outside_known_, outside_range_);
}

void World::take_down(StartReason reason, double seconds) {
    const std::int64_t down_ms = kStartMs + std::llround(seconds * kMillisecondsPerSecond);
    down_until_ms_ = now_ms_ + down_ms;
    is_down_ = true;
    start_reason_ = reason;
}

void World::start_thermostat() {
    if (!first_start_) {
        counter_offset_ms_ = 0;
    }
    first_start_ = false;
    is_down_ = false;
    started_ms_ = now_ms_;
    settings_touched_ = true;
    input_.clock.valid = false;
    for (SourceWatch& source : room_watches_) {
        source.restart(now_ms_);
    }
    for (SourceWatch& source : outside_watches_) {
        source.restart(now_ms_);
    }
    room_range_.clear();
    outside_range_.clear();
    room_known_ = false;
    outside_known_ = false;
    outside_is_of_boiler_ = false;
    outside_unknown_count_ = 0;
    last_answer_ms_ = now_ms_;
    link_good_since_ms_ = now_ms_;
    limits_ms_ = now_ms_;
    highest_flow_lately_c_ = std::max(highest_flow_c_, kAssumedLimitC);
}

void World::advance_physics() {
    if (now_ms_ != 0 && now_ms_ - physics_ms_ < kPhysicsMs) {
        return;
    }
    const double seconds = static_cast<double>(now_ms_ - physics_ms_) / kMillisecondsPerSecond;
    physics_ms_ = now_ms_;
    const WallClock local = central_european_time(scenario_.start_unix_s + now_ms_ / kSecondMs);
    const auto seconds_of_hour = static_cast<double>(local.unix_s % static_cast<std::int64_t>(kSecondsPerHour));
    hour_of_day_ = std::fmod(local.hour + seconds_of_hour / kSecondsPerHour, kHoursPerDay);
    weather_ = weather_at(scenario_.seed, now_ms_, hour_of_day_, knobs_);
    boiler_.advance(now_ms_, seconds, house_.air_c(), knobs_);
    house_.advance(seconds, {.heating_w = boiler_.radiator_w(house_.air_c()),
                             .weather = weather_,
                             .loss_w_per_k = knobs_[Knob::LossWPerK],
                             .window_open = knobs_.is_on(Knob::Window)});
    if (landlord_ != nullptr) {
        house_ = landlord_->house_;
    }
}

void World::take_uart(std::span<const std::uint8_t> bytes) {
    stm32_.take(bytes, now_ms_, boiler_, knobs_, weather_.outside_c);
}

}  // namespace ot3::sim
