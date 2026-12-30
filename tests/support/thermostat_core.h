#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "ot3/boiler_side.h"
#include "ot3/elapsed.h"
#include "ot3/room_side.h"
#include "ot3/stm_frame.h"

namespace ot3::test {

/// What outlives a restart. The device keeps it in flash, in RTC memory and at the MQTT broker, here the test does.
struct Kept {
    link::CapabilityRecord capabilities;  ///< flash
    float rtc_integral = 0.0F;            ///< RTC memory: 0 after a power cut
    std::string retained_integral;        ///< MQTT broker; empty = none
};

/// The device has no common time for one round. The main loop reads the clock at the start of a pass; a value that is
/// taken during the pass carries its own, later time; and the boiler has a task of its own. In milliseconds after
/// `CoreInput::now_ms`; negative = before it.
struct Moments {
    std::int32_t pass_ms = 0;  ///< the begin of the main loop's pass
    std::int32_t pushed_room_ms = 0;
    std::int32_t pushed_outside_ms = 0;
    std::int32_t weather_ms = 0;
    std::int32_t boiler_task_ms = 0;
    bool boiler_task_first = false;  ///< it runs before the main loop has handed anything over
};

/// What has arrived since the step before, and what holds now.
struct CoreInput {
    std::uint32_t now_ms = 0;  ///< may wrap; starts anywhere
    bool network = true;       ///< connected, also to the MQTT broker
    std::uint32_t unix_time_s = 0;
    control::LocalTime time{};
    control::ControlSettings settings;
    bool settings_changed = false;
    control::SensorReading ble;
    std::optional<float> pushed_room_c;
    std::optional<float> pushed_outside_c;
    std::optional<float> weather_c;            ///< an answer of the chosen weather service
    std::span<const std::uint8_t> from_stm32;  ///< bytes of the UART
    Moments moments;
    bool main_loop_is_busy = false;  ///< its pass before this one is still going on: only the boiler's task runs
};

/// Both halves of the core in one thread, without the queues of the firmware between them. No clock and no global
/// state: two of them can run side by side.
class ThermostatCore {
public:
    ThermostatCore(const Deviations& deviations, const Kept& kept, std::uint32_t now_ms,
                   control::BuiltinSensorPort& builtin, control::HybridPort& hybrid)
        : kept_(kept),
          builtin_(builtin),
          hybrid_(hybrid),
          room_(deviations),
          boiler_(deviations, now_ms, kept.capabilities),
          stored_ms_(now_ms) {
        boiler_.use_burner_diary(&burner_diary_);
    }
    ThermostatCore(const ThermostatCore&) = delete;  // the controller points to the diary

    /// Runs everything that is due and appends the bytes for the STM32. An answer to them can count in the next step at
    /// the earliest, so words go out at the pace of the device only with steps of 100 ms.
    void step(const CoreInput& input, std::vector<std::uint8_t>& to_stm32) {
        if (!started_) {
            append(link::encode_status_request(), to_stm32);
            settings_pass(input, input.now_ms, true);  // nothing arrives before the settings are known
        }
        if (input.moments.boiler_task_first && started_) {
            boiler_task(input, to_stm32);
            main_loop(input);
        } else {
            main_loop(input);
            boiler_task(input, to_stm32);
        }
        started_ = true;
    }

    [[nodiscard]] const Kept& kept() const { return kept_; }
    [[nodiscard]] RoomSide& room() { return room_; }
    [[nodiscard]] const RoomSide& room() const { return room_; }
    [[nodiscard]] BoilerSide& boiler() { return boiler_; }
    [[nodiscard]] const BoilerSide& boiler() const { return boiler_; }
    /// The bits that ID 0 would carry now.
    [[nodiscard]] Requests requests(std::uint32_t now_ms) const { return boiler_.granted_requests(now_ms, hybrid_); }

private:
    static void append(const link::OutgoingFrame& frame, std::vector<std::uint8_t>& to_stm32) {
        to_stm32.insert(to_stm32.end(), frame.bytes().begin(), frame.bytes().end());
    }

    /// Before or after the time of the pass, over the wrap of the counter, too.
    [[nodiscard]] static std::uint32_t moment(const CoreInput& input, std::int32_t after_ms) {
        return input.now_ms + static_cast<std::uint32_t>(after_ms);
    }

    void main_loop(const CoreInput& input) {
        if (!input.main_loop_is_busy) {
            const std::uint32_t pass_ms = moment(input, input.moments.pass_ms);
            take_arrivals(input, pass_ms);
            settings_pass(input, pass_ms, input.settings_changed || std::exchange(capabilities_changed_, false));
        }
    }

    void boiler_task(const CoreInput& input, std::vector<std::uint8_t>& to_stm32) {
        const std::uint32_t now_ms = moment(input, input.moments.boiler_task_ms);
        keep(input, now_ms);
        if (!started_ || has_elapsed(now_ms, passed_ms_, sleep_ms_)) {
            boiler_pass(input, now_ms, to_stm32);
        }
    }

    void settings_pass(const CoreInput& input, std::uint32_t now_ms, bool settings_changed) {
        const control::SourceReadings readings{.ble = input.ble, .boiler = boiler_.outside()};
        (void)room_.sensors().run(now_ms, input.settings, settings_changed, readings, builtin_);
    }

    void take_arrivals(const CoreInput& input, std::uint32_t pass_ms) {
        for (const std::uint8_t byte : input.from_stm32) {
            if (const std::optional<link::OpenThermAnswer> answer = room_.take_byte(pass_ms, byte)) {
                const link::AnswerResult result = boiler_.take_answer(pass_ms, *answer);
                kept_.capabilities.outside_was_not_zero |= result.store_outside_was_not_zero;
            }
        }
        control::SettingsPass& sensors = room_.sensors();
        if (input.pushed_room_c.has_value()) {
            (void)sensors.pushed_room().push(moment(input, input.moments.pushed_room_ms), *input.pushed_room_c);
        }
        if (input.pushed_outside_c.has_value()) {
            (void)sensors.pushed_outside().push(moment(input, input.moments.pushed_outside_ms),
                                                *input.pushed_outside_c);
        }
        if (input.weather_c.has_value()) {
            weather(input.settings.sensors.outside_source)
                .take(moment(input, input.moments.weather_ms), *input.weather_c, *input.weather_c);
        }
    }

    control::WeatherReport& weather(control::OutsideSource source) {
        switch (source) {
            case control::OutsideSource::WeatherApi:
                return room_.sensors().weather_api();
            case control::OutsideSource::OpenWeatherMap:
                return room_.sensors().open_weather_map();
            default:
                return room_.sensors().diyless_weather();
        }
    }

    /// Integral every 250 ms, capability map every hour.
    void keep(const CoreInput& input, std::uint32_t now_ms) {
        constexpr std::uint32_t kIntegralMs = 250;
        constexpr std::uint32_t kCapabilitiesMs = 3'600'000;
        if (has_elapsed(now_ms, stored_ms_, kCapabilitiesMs)) {
            stored_ms_ = now_ms;
            const link::CapabilityRecord record = boiler_.hourly_capability_record(kept_.capabilities);
            capabilities_changed_ = record != kept_.capabilities;
            kept_.capabilities = record;
        }
        if (integral_ms_.has_value() && !has_elapsed(now_ms, *integral_ms_, kIntegralMs)) {
            return;
        }
        integral_ms_ = now_ms;
        if (input.network && !std::exchange(had_network_, true) && !kept_.retained_integral.empty()) {
            (void)boiler_.take_integral_message(now_ms, kept_.retained_integral);  // the broker sends it at once
        }
        const BoilerSide::IntegralResult result =
            boiler_.integral_pass({.now_ms = now_ms, .unix_time_s = input.unix_time_s, .network = input.network},
                                  kept_.rtc_integral, hybrid_);
        if (result.order.write_rtc) {
            kept_.rtc_integral = result.value;
        }
        if (result.order.publish) {
            kept_.retained_integral = control::integral_text(result.value, input.unix_time_s).view();
        }
    }

    void boiler_pass(const CoreInput& input, std::uint32_t now_ms, std::vector<std::uint8_t>& to_stm32) {
        const BoilerSide::PassResult result = boiler_.pass(now_ms, room_.sensors().orders(), input.time, hybrid_);
        passed_ms_ = now_ms;
        sleep_ms_ = result.link.sleep_ms;
        kept_.capabilities.ch_limit_c = boiler_.link().ch_limit.limit_to_undo_c();
        if (result.link.sent.has_value()) {
            append(link::encode_opentherm_request(result.link.sent->word), to_stm32);
        }
    }

    Kept kept_;
    control::BuiltinSensorPort& builtin_;
    control::HybridPort& hybrid_;
    RoomSide room_;
    control::BurnerDiary burner_diary_;
    BoilerSide boiler_;
    std::uint32_t stored_ms_;
    bool capabilities_changed_ = false;
    std::optional<std::uint32_t> integral_ms_;
    bool had_network_ = false;
    std::uint32_t passed_ms_ = 0;
    std::uint32_t sleep_ms_ = 0;
    bool started_ = false;
};

}  // namespace ot3::test
