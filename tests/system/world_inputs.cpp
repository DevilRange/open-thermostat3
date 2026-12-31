// What reaches the thermostat, and what the rules may take for granted about it.
#include <algorithm>
#include <cmath>
#include <optional>

#include "calendar.h"
#include "expectation.h"
#include "ot_word.h"
#include "world.h"

namespace ot3::sim {

namespace {

constexpr std::int64_t kClockArrivesMs = 5 * kSecondMs;
constexpr std::int64_t kBuiltinPeriodMs = kSecondMs;
constexpr std::int64_t kExternalPeriodMs = 5 * kSecondMs;
constexpr std::int64_t kBlePeriodMs = kMinuteMs;
constexpr std::int64_t kDiylessPeriodMs = 15 * kMinuteMs;
constexpr std::int64_t kWeatherPeriodMs = 10 * kMinuteMs;

// Silence after which a source has failed (spec 01, 8.4 and 8.5; Bluetooth: 4.2, three times the interval).
constexpr std::int64_t kWiredLimitMs = 120 * kSecondMs;
constexpr std::int64_t kPushedLimitMs = 960 * kSecondMs;
constexpr std::int64_t kBleLimitMs = 3 * kBlePeriodMs;
constexpr std::int64_t kWeatherLimitMs = 900 * kSecondMs;

constexpr std::int64_t kLinkGapMs = 5 * kSecondMs;         // answers come at least this often on a healthy line
constexpr std::int64_t kLimitsArriveMs = 100 * kSecondMs;  // all slow IDs once: 85 s (spec 02, 8.2)
constexpr double kNoUserLimitC = 11.0;                     // CH max below this means "none"
constexpr int kUnknownIsFinal = 3;  // answers UNKNOWN-DATAID until an ID is given up (spec 02, 4.7)

SendingRules every(std::int64_t period_ms) {
    return {.period_ms = period_ms, .longest_delay_ms = 2 * kSecondMs};
}

std::int64_t period_of(RoomSource source, const Knobs& knobs) {
    switch (source) {
        case RoomSource::Pushed:
            return std::llround(knobs[Knob::PushPeriodS] * static_cast<double>(kSecondMs));
        case RoomSource::Ble:
            return kBlePeriodMs;
        case RoomSource::External:
            return kExternalPeriodMs;
        case RoomSource::Builtin:
            break;
    }
    return kBuiltinPeriodMs;
}

std::int64_t limit_of(RoomSource source) {
    if (source == RoomSource::Pushed) {
        return kPushedLimitMs;
    }
    return source == RoomSource::Ble ? kBleLimitMs : kWiredLimitMs;
}

std::int64_t period_of(OutsideSource source, const Knobs& knobs) {
    if (source == OutsideSource::External) {
        return kExternalPeriodMs;
    }
    if (source == OutsideSource::Pushed) {
        return period_of(RoomSource::Pushed, knobs);
    }
    return source == OutsideSource::Diyless ? kDiylessPeriodMs : kWeatherPeriodMs;
}

std::int64_t limit_of(OutsideSource source) {
    if (source == OutsideSource::External) {
        return kWiredLimitMs;
    }
    if (source == OutsideSource::Pushed) {
        return kPushedLimitMs;
    }
    return kWeatherLimitMs;
}

/// A little more than one period, but never so long that the source may already have failed.
std::int64_t allowed_gap(std::int64_t period_ms, std::int64_t limit_ms) {
    return std::min(period_ms + period_ms / 4 + 5 * kSecondMs, limit_ms - 5 * kSecondMs);
}

/// For the vendor's weather service ours takes the boiler's value (docs/design-decisions.md, 65).
bool from_boiler(OutsideSource source) {
    return source == OutsideSource::Boiler || source == OutsideSource::BoilerDefault ||
           source == OutsideSource::Diyless;
}

bool from_weather_service(OutsideSource source) {
    return source == OutsideSource::Diyless || source == OutsideSource::WeatherApi ||
           source == OutsideSource::OpenWeatherMap;
}

}  // namespace

void World::read_clock() {
    const bool online = knobs_.is_on(Knob::Network) && now_ms_ - network_since_ms_ >= kClockArrivesMs &&
                        now_ms_ - started_ms_ >= kClockArrivesMs;
    input_.network = knobs_.is_on(Knob::Network);
    const std::int64_t unix_s = scenario_.start_unix_s + now_ms_ / kSecondMs + std::llround(knobs_[Knob::ClockErrorS]);
    const bool valid = input_.clock.valid || online;
    if (valid && (!input_.clock.valid || unix_s != input_.clock.unix_s)) {
        input_.clock = central_european_time(unix_s);
    }
}

void World::read_settings() {
    const auto value = [this](Knob knob) { return static_cast<float>(knobs_[knob]); };
    const float setpoint_c = static_cast<float>(household_.setpoint(now_ms_, input_.clock, knobs_));
    input_.settings_changed = settings_touched_ || setpoint_c != input_.settings.room_setpoint_c;
    if (!input_.settings_changed) {
        return;
    }
    settings_touched_ = false;
    settings_ms_ = now_ms_;
    input_.settings = {.mode = static_cast<HeatingMode>(knobs_.number(Knob::Mode)),
                       .algorithm = static_cast<Algorithm>(knobs_.number(Knob::Algorithm)),
                       .room_setpoint_c = setpoint_c,
                       .kp = value(Knob::Kp),
                       .ki = value(Knob::Ki),
                       .band_top_k = value(Knob::BandTopK),
                       .band_bottom_k = value(Knob::BandBottomK),
                       .curve_offset_c = value(Knob::CurveOffsetC),
                       .curve_slope = value(Knob::CurveSlope),
                       .room_filter_factor = value(Knob::RoomFilter),
                       .ch_min_c = value(Knob::ChMinC),
                       .ch_max_c = value(Knob::ChMaxC),
                       .pid_floor_c = value(Knob::PidFloorC),
                       .manual_setpoint_c = value(Knob::ManualC),
                       .heat_on_sensor_failure = knobs_.is_on(Knob::HeatOnFailure),
                       .sensor_failure_setpoint_c = value(Knob::FailureC),
                       .room_source = static_cast<RoomSource>(knobs_.number(Knob::RoomSource)),
                       .outside_source = static_cast<OutsideSource>(knobs_.number(Knob::OutsideSource)),
                       .hot_water = knobs_.is_on(Knob::HotWater),
                       .hot_water_setpoint_c = value(Knob::HotWaterC),
                       .legionella_boost = knobs_.is_on(Knob::Legionella),
                       .legionella_weekday = static_cast<std::uint8_t>(knobs_.number(Knob::LegionellaWeekday)),
                       .burner_protection = static_cast<std::uint8_t>(knobs_.number(Knob::BurnerProtection)),
                       .sensor_fallback = knobs_.is_on(Knob::SensorFallback)};
}

SendingRules World::push_rules() const {
    return {.period_ms = period_of(RoomSource::Pushed, knobs_),
            .loss_percent = knobs_.is_on(Knob::Network) ? knobs_[Knob::PushLossPercent] : 100.0,
            .longest_delay_ms = 3 * kSecondMs};
}

void World::room_value(RoomSource source, const Reading& reading) {
    if (is_down_ || (source == RoomSource::Pushed && is_nonsense(reading.value_c))) {
        return;
    }
    room_watches_.at(static_cast<std::size_t>(source)).arrived(now_ms_, reading);
    if (source == input_.settings.room_source) {
        room_known_ = true;
        room_range_.add(room_values_ms_, static_cast<double>(reading.value_c));
    }
}

void World::outside_value(OutsideSource source, const Reading& reading) {
    if (is_down_ || (source == OutsideSource::Pushed && is_nonsense(reading.value_c))) {
        return;
    }
    outside_watches_.at(static_cast<std::size_t>(source)).arrived(now_ms_, reading);
    if (source == input_.settings.outside_source ||
        (source == OutsideSource::Boiler && from_boiler(input_.settings.outside_source))) {
        outside_known_ = true;
        outside_is_of_boiler_ = source == OutsideSource::Boiler;
        outside_range_.extend(now_ms_);  // the thermostat has worked with the last one until now, however old it is
        outside_range_.add(now_ms_, static_cast<double>(reading.value_c));
    }
}

void World::read_sensors() {
    if (now_ms_ >= next_builtin_ms_) {
        next_builtin_ms_ = now_ms_ + kBuiltinPeriodMs;
        const std::optional<Reading> reading =
            builtin_.read(now_ms_, house_.air_c() + knobs_[Knob::BuiltinWarmerK], fault(Knob::BuiltinFault));
        input_.builtin_c = reading ? std::optional{reading->value_c} : std::nullopt;
        if (reading) {
            room_value(RoomSource::Builtin, *reading);
        }
    }
    read_external();
    read_room_senders();
    read_outside_senders();
}

void World::read_external() {
    if (now_ms_ < next_external_ms_) {
        return;
    }
    next_external_ms_ = now_ms_ + kExternalPeriodMs;
    // The same probe can hang in the room or outside, depending on what it is used for.
    const bool is_outside = input_.settings.outside_source == OutsideSource::External &&
                            input_.settings.room_source != RoomSource::External;
    const double true_c = is_outside ? weather_.outside_c : house_.air_c();
    const std::optional<Reading> reading = external_.read(now_ms_, true_c, fault(Knob::ExternalFault));
    if (reading && !knobs_.is_on(Knob::Stm32Silent)) {
        stm32_.report_sensor(from_stm32_, reading->value_c);
        room_value(RoomSource::External, *reading);
        outside_value(OutsideSource::External, *reading);
    }
}

void World::read_room_senders() {
    const std::optional<Reading> pushed =
        pushed_room_.poll(now_ms_, house_.air_c(), fault(Knob::PushedFault), push_rules());
    const std::optional<Reading> ble = ble_.poll(now_ms_, house_.air_c(), fault(Knob::BleFault), every(kBlePeriodMs));
    input_.pushed_room_c = pushed ? std::optional{pushed->value_c} : std::nullopt;
    input_.ble_c = ble ? std::optional{ble->value_c} : std::nullopt;
    if (pushed) {
        room_value(RoomSource::Pushed, *pushed);
    }
    if (ble) {
        room_value(RoomSource::Ble, *ble);
    }
}

void World::read_outside_senders() {
    const OutsideSource source = input_.settings.outside_source;
    const std::optional<Reading> pushed =
        pushed_outside_.poll(now_ms_, weather_.outside_c, fault(Knob::OutsidePushFault), push_rules());
    input_.pushed_outside_c = pushed ? std::optional{pushed->value_c} : std::nullopt;
    if (pushed) {
        outside_value(OutsideSource::Pushed, *pushed);
    }
    input_.weather_c.reset();
    if (from_weather_service(source) && knobs_.is_on(Knob::Network)) {
        const std::optional<Reading> weather = weather_service_.poll(
            now_ms_, weather_.outside_c, fault(Knob::WeatherFault), every(period_of(source, knobs_)));
        if (weather) {
            input_.weather_c = weather->value_c;
            if (source != OutsideSource::Diyless) {  // only the original looks at this one
                outside_value(source, *weather);
            }
        }
    }
}

void World::exchange_answers() {
    const std::uint32_t word = stm32_.deliver(now_ms_, from_stm32_);
    if (word == 0 || is_down_ || !parity_is_even(word) || unpack(word).type < WordType::ReadAck) {
        return;
    }
    if (now_ms_ - last_answer_ms_ > kLinkGapMs) {
        link_good_since_ms_ = now_ms_;
    }
    last_answer_ms_ = now_ms_;
    note_answer(word);
}

void World::note_answer(std::uint32_t word) {
    const Word answer = unpack(word);
    if (answer.id != data_id::kOutsideTemperature) {
        return;
    }
    if (answer.type == WordType::UnknownDataId) {
        ++outside_unknown_count_;
        return;
    }
    if (answer.type == WordType::DataInvalid) {
        outside_watches_.at(static_cast<std::size_t>(OutsideSource::Boiler)).restart(now_ms_);
        return;
    }
    outside_unknown_count_ = 0;  // only an acknowledge does this
    const float value_c = static_cast<float>(from_f88(answer.data));
    boiler_outside_seen_ = boiler_outside_seen_ || value_c != 0.0F;
    if (boiler_outside_seen_) {
        outside_value(OutsideSource::Boiler, {.value_c = value_c});
    }
}

void World::watch_limits() {
    const double user_c = std::floor(knobs_[Knob::ChMaxC]);
    const bool boiler_tells = !knobs_.is_on(Knob::BoilerSimple);
    double limit_c = boiler_tells ? std::min(boiler_.own_max_setpoint_c(), boiler_.upper_bound_c()) : kAssumedLimitC;
    if (user_c >= kNoUserLimitC) {
        limit_c = std::min(limit_c, user_c);
    }
    if (limit_c != highest_flow_c_) {
        highest_flow_lately_c_ = std::max(highest_flow_lately_c_, limit_c);
        highest_flow_c_ = limit_c;
        limits_ms_ = now_ms_;
    }
    const bool answers_come = now_ms_ - last_answer_ms_ <= kLinkGapMs;
    if (answers_come && now_ms_ - limits_ms_ > kLimitsArriveMs && now_ms_ - link_good_since_ms_ > kLimitsArriveMs) {
        highest_flow_lately_c_ = highest_flow_c_;
    }
}

void World::update_watches() {
    for (std::size_t i = 0; i < room_watches_.size(); ++i) {
        const auto source = static_cast<RoomSource>(i);
        room_watches_.at(i).update(now_ms_, allowed_gap(period_of(source, knobs_), limit_of(source)));
    }
    for (std::size_t i = 0; i < outside_watches_.size(); ++i) {
        const auto source = static_cast<OutsideSource>(i);
        if (!from_boiler(source)) {  // the boiler's value has no age
            outside_watches_.at(i).update(now_ms_, allowed_gap(period_of(source, knobs_), limit_of(source)));
        }
    }
    if (from_boiler(input_.settings.outside_source) && outside_truth().has_value) {
        boiler_outside_ms_ = now_ms_;
    }
}

void World::update_ranges() {
    constexpr double kTimeConstants = 7.0;  // after them, less than a thousandth of a step is left in the filter
    const RoomSource source = input_.settings.room_source;
    const std::int64_t period_ms = period_of(source, knobs_);
    const std::int64_t silent_ms = room_watches_.at(static_cast<std::size_t>(source)).truth(now_ms_).silent_ms;
    // Without new values the filter does not come closer to the right one: it goes to the last value, or stands still
    // (spec 01, 4.3: it is never restarted). So only time with values lets the older ones be forgotten.
    room_values_ms_ += silent_ms <= allowed_gap(period_ms, limit_of(source)) ? tick_ms_ : 0;
    const double seconds = kTimeConstants / room_filter_factor(input_.settings);
    const std::int64_t filter_ms = std::llround(seconds * static_cast<double>(kSecondMs));
    room_range_.forget_before(room_values_ms_ - filter_ms - 2 * period_ms - kMinuteMs);
    outside_range_.forget_before(now_ms_ - 2 * period_of(input_.settings.outside_source, knobs_) - kMinuteMs);
}

SourceTruth World::room_truth() const {
    const RoomSource source = input_.settings.room_source;
    SourceTruth truth = room_watches_.at(static_cast<std::size_t>(source)).truth(now_ms_);
    truth.period_ms = period_of(source, knobs_);
    truth.limit_ms = limit_of(source);
    truth.pending = truth.silent_ms >= now_ms_ - room_chosen_ms_;
    truth.good_ms = std::min(truth.good_ms, now_ms_ - room_chosen_ms_);
    truth.silent_ms = std::min(truth.silent_ms, now_ms_ - room_chosen_ms_);
    return truth;
}

SourceTruth World::outside_truth() const {
    const OutsideSource source = input_.settings.outside_source;
    const std::size_t index = static_cast<std::size_t>(from_boiler(source) ? OutsideSource::Boiler : source);
    SourceTruth truth = outside_watches_.at(index).truth(now_ms_);
    truth.period_ms = period_of(source, knobs_);
    truth.limit_ms = from_boiler(source) ? 0 : limit_of(source);
    truth.good_ms = std::min(truth.good_ms, now_ms_ - outside_chosen_ms_);
    truth.silent_ms = std::min(truth.silent_ms, now_ms_ - outside_chosen_ms_);
    if (from_boiler(source) && outside_unknown_count_ >= kUnknownIsFinal) {
        truth.has_value = false;
        truth.good_ms = 0;
    }
    return truth;
}

Truth World::truth() const {
    const auto span_of = [](const RecentRange& range) {
        return range.empty() ? std::nullopt
                             : std::optional{Temperatures{.lowest_c = range.lowest(), .highest_c = range.highest()}};
    };
    return {.now_ms = now_ms_,
            .tick_ms = tick_ms_,
            .running_ms = is_down_ ? 0 : now_ms_ - started_ms_ + tick_ms_,
            .settings = input_.settings,
            .settings_age_ms = now_ms_ - settings_ms_,
            .room = room_truth(),
            .room_known = room_known_,
            .room_lately = span_of(room_range_),
            .outside = outside_truth(),
            .outside_known = outside_known_,
            .outside_is_of_boiler = outside_is_of_boiler_,
            .boiler_outside_gone_ms = now_ms_ - boiler_outside_ms_,
            .outside_lately = span_of(outside_range_),
            .link_silent_ms = now_ms_ - last_answer_ms_,
            .link_good_ms = now_ms_ - last_answer_ms_ > kLinkGapMs ? 0 : now_ms_ - link_good_since_ms_,
            .highest_flow_c = highest_flow_c_,
            .highest_flow_lately_c = highest_flow_lately_c_,
            .limits_age_ms = now_ms_ - limits_ms_,
            .words = stm32_.words(),
            .air_c = house_.air_c(),
            .outside_c = weather_.outside_c,
            .water_c = boiler_.flow_c(),
            .return_c = boiler_.return_c(),
            .flame = boiler_.flame(),
            .hot_water = boiler_.making_hot_water(),
            .window_open = knobs_.is_on(Knob::Window),
            .boiler_hot_water_c = boiler_.hot_water_setpoint_c(),
            .input = &input_,
            .knobs = &knobs_};
}

}  // namespace ot3::sim
