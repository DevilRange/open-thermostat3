#include "ot3/ot_link.h"

#include <algorithm>

#include "ot3/elapsed.h"
#include "ot3/ot_answers.h"
#include "ot3/ot_data_id.h"
#include "ot3/ot_frame.h"

namespace ot3::link {

namespace {

constexpr std::uint32_t kControlPeriodMs = 1000;
constexpr std::uint32_t kWordAfterAnswerMs = 500;
constexpr std::uint32_t kMaxSleepMs = 500;
constexpr std::uint32_t kSleepWhileWaitingMs = 100;
constexpr std::uint8_t kMaxModulationTimes = 3;
constexpr std::uint8_t kStatusOldAfterS = 30;  // F05

ScheduleConditions schedule_conditions(const OpenThermLink& link, std::uint32_t now_ms, const ControlRequest& request) {
    const bool cooling_in_use = request.cooling_mode || link.history.cooling_level_sent != 0;
    return {
        .boiler_fault = link.boiler.fault,
        .cooling_in_use = cooling_in_use && link.boiler.cooling_supported,
        .leave_out_max_modulation =
            !link.settings.repeat_max_modulation && link.history.max_modulation_sent >= kMaxModulationTimes,
        .leave_out_dhw_setpoint =
            link.dhw_setpoint.is_left_out(request.wishes.hot_water, link.dhw_boost, link.boiler, now_ms),
        .leave_out_room_temperature = link.deviations.works_without_room_value && !request.room_known,
    };
}

/// The word that failed, or the next one of the schedule (spec 02, 4.5 step 3).
std::uint32_t next_word(OpenThermLink& link, std::uint32_t now_ms, const ControlRequest& request) {
    if (link.repeat.must_repeat(now_ms)) {
        return link.last_word;
    }
    link.repeat.stop();
    const std::uint8_t id = link.schedule.next_id();
    const std::uint32_t word = build_word_for(link, id, now_ms, request);
    link.ignored_words.on_new_word(id);
    link.schedule.advance(schedule_conditions(link, now_ms, request), link.capabilities);
    link.last_word = word;
    return word;
}

/// Time until a moment. One that is in the past gives a huge number, so that the other limits apply (spec 02, 4.5).
std::uint32_t time_until(std::uint32_t moment_ms, std::uint32_t from_ms) {
    return elapsed_ms(moment_ms, from_ms);
}

std::uint32_t sleep_time(const OpenThermLink& link, std::uint32_t now_ms) {
    const std::uint32_t for_word_ms = link.adapter.is_waiting()
                                          ? kSleepWhileWaitingMs
                                          : time_until(link.presence.last_answer_ms() + kWordAfterAnswerMs, now_ms);
    const std::uint32_t for_control_ms = time_until(link.last_control_ms + kControlPeriodMs, now_ms);
    return std::min({for_word_ms, for_control_ms, kMaxSleepMs});
}

/// The boiler has heard the last word with this data ID: it has answered it, in whatever way, or has ignored it.
void count_heard_word(RequestHistory& history, std::uint8_t data_id) {
    if (data_id == data_id::kMaxModulation && history.max_modulation_is_open) {
        history.max_modulation_is_open = false;
        ++history.max_modulation_sent;
    }
}

/// What an answer means for what we have written: for its own ID, and for the word before.
void note_written_values(OpenThermLink& link, const Frame& answer) {
    count_heard_word(link.history, answer.data_id);
    link.dhw_setpoint.on_answer(answer);
    link.ch_limit.on_answer(answer, link.settings.max_ch_setpoint_c, link.boiler);
    const std::optional<std::uint8_t> ignored_id = link.ignored_words.on_answer(answer.data_id);
    if (ignored_id.has_value()) {
        link.dhw_setpoint.on_ignored(*ignored_id);
        link.ch_limit.on_ignored(*ignored_id);
        count_heard_word(link.history, *ignored_id);
    }
}

/// The answers that change the user's setpoints.
void take_setpoints(OpenThermLink& link, const Frame& answer) {
    if (!is_acknowledge(answer.type)) {
        return;
    }
    if (answer.data_id == data_id::kRemoteRoomSetpoint) {
        link.room_target.on_remote_setpoint(from_f88(answer.data));
    } else if (answer.data_id == data_id::kOverrideFunction) {
        link.room_target.on_override_function(low_byte(answer.data));
    } else if (answer.data_id == data_id::kDhwSetpoint && answer.type == MessageType::ReadAck) {
        link.settings.dhw_setpoint_c = static_cast<float>(high_byte(answer.data));
    }
}

}  // namespace

OpenThermLink make_link(std::uint32_t now_ms, const Deviations& deviations) {
    return {
        .deviations = deviations,
        .settings = {},
        .boiler = {},
        .presence = BoilerPresence(now_ms, deviations.lost_until_answered),
        .status = BoilerPresence(now_ms, true, kStatusOldAfterS),
        .capabilities = CapabilityMap(deviations.no_quarantine_for_steady_values),
        .health = HealthCheck(deviations.impossible_modulation_proves_nothing),
        .exhaust_format = {},
        .room_target = {},
        .dhw_boost = DhwBoost(deviations.boost_ends_for_good),
        .dhw_setpoint = DhwSetpointWriter(deviations),
        .ch_limit = ChLimitWriter(deviations),
        .statistics = {},
        .adapter = LinkAdapter(deviations.wrap_safe_timers),
        .schedule = {},
        .history = {},
        .repeat = {},
        .ignored_words = {},
        .log_clock = LogClock(deviations.wrap_safe_timers),
        .last_word = 0,
        .last_control_ms = now_ms,
    };
}

void apply_settings(OpenThermLink& link, const LinkSettings& settings) {
    set_max_modulation(link, settings.max_modulation_percent, settings.repeat_max_modulation);
    link.settings.master_id = settings.master_id;
    link.settings.max_ch_setpoint_c = settings.max_ch_setpoint_c;
    link.settings.dhw_setpoint_c = settings.dhw_setpoint_c;
    link.settings.finds_exhaust_format = settings.finds_exhaust_format;
    link.exhaust_format.enable(settings.finds_exhaust_format, link.boiler);
}

void load_capabilities(OpenThermLink& link, const CapabilityRecord& stored) {
    const bool is_of_this_boiler = link.capabilities.load(stored, boiler_identity(link.boiler));
    link.boiler.outside_was_not_zero = is_of_this_boiler && stored.outside_was_not_zero;
    link.ch_limit.restore(is_of_this_boiler ? stored.ch_limit_c : std::uint8_t{0});
}

CapabilityRecord hourly_capability_record(OpenThermLink& link, const CapabilityRecord& stored) {
    const std::uint16_t identity = boiler_identity(link.boiler);
    if (link.capabilities.start_again_if_replaced(stored.identity, identity)) {
        link.boiler.outside_was_not_zero = false;
        link.ch_limit.restore(0);
    }
    return {
        .unsupported = link.capabilities.mask_of(Capability::Unsupported),
        .quarantined = link.capabilities.mask_of(Capability::Quarantined),
        .identity = identity != 0 ? identity : stored.identity,
        .outside_was_not_zero = link.boiler.outside_was_not_zero,
        .ch_limit_c = link.ch_limit.limit_to_undo_c(),
    };
}

void set_max_modulation(OpenThermLink& link, std::uint8_t percent, bool repeat) {
    const std::uint8_t limit_percent = std::min(percent, kFullModulationPercent);
    if (link.settings.max_modulation_percent != limit_percent || link.settings.repeat_max_modulation != repeat) {
        link.settings.max_modulation_percent = limit_percent;
        link.settings.repeat_max_modulation = repeat;
        link.history.max_modulation_sent = 0;
        link.history.max_modulation_is_open = false;  // it carries the old value
    }
}

ControlWork begin_pass(OpenThermLink& link, std::uint32_t now_ms, const PassInput& input) {
    link.presence.update(now_ms);
    link.status.update(now_ms);
    link.dhw_boost.update(now_ms);
    const bool target_moved = link.room_target.update(input.own_setpoint_c);
    const bool is_due = has_elapsed(now_ms, link.last_control_ms, kControlPeriodMs);
    if (is_due || (target_moved && input.room_known)) {
        link.last_control_ms = now_ms;
    }
    if (!is_due && !target_moved) {
        return ControlWork::None;
    }
    if (!input.room_known) {
        return ControlWork::CoolingOnly;
    }
    link.health.run(now_ms, link.boiler, link.settings.max_modulation_percent, input.calibrating, link.capabilities);
    return ControlWork::Full;
}

PassResult exchange(OpenThermLink& link, std::uint32_t now_ms, const ControlRequest& request) {
    PassResult result;
    result.stm32_timed_out = link.adapter.tick(now_ms);
    if (link.adapter.is_idle()) {
        const std::uint32_t word = next_word(link, now_ms, request);
        link.adapter.on_word_sent(now_ms);
        ++link.statistics.sent;
        result.sent = TrafficEntry{.time_ms = link.log_clock.next(now_ms), .word = word, .from_boiler = false};
    }
    result.sleep_ms = sleep_time(link, now_ms);
    return result;
}

AnswerResult handle_answer(OpenThermLink& link, std::uint32_t now_ms, const OpenThermAnswer& answer) {
    AnswerResult result;
    result.received = {.time_ms = link.log_clock.next(now_ms), .word = answer.word, .from_boiler = true};
    result.accepted = is_accepted_answer(answer.word);
    link.adapter.on_answer(now_ms);
    if (result.accepted) {
        const Frame frame = parse_word(answer.word);
        const bool was_lost = link.presence.is_lost(now_ms);
        link.presence.on_answer(now_ms);
        link.capabilities.learn(frame);
        evaluate_answer(frame, link.deviations, link.boiler);
        if (frame.data_id == data_id::kStatus && is_acknowledge(frame.type)) {
            link.status.on_answer(now_ms);
        }
        link.exhaust_format.on_answer(now_ms, frame, was_lost, link.boiler);
        take_setpoints(link, frame);
        if (link.deviations.boiler_zero_is_a_value && shows_outside_sensor(frame)) {
            result.store_outside_was_not_zero = !link.boiler.outside_was_not_zero;
            link.boiler.outside_was_not_zero = true;
        }
        note_written_values(link, frame);
        result.ch_limits_answered = is_ch_limit_answer(frame);
    }
    const AnswerVerdict verdict = judge_answer(answer.word, answer.status);
    count_error(link.statistics, verdict.error);
    if (verdict.repeat == RepeatDecision::Start) {
        link.ignored_words.on_failure();
    }
    link.repeat.apply(verdict.repeat, now_ms);
    return result;
}

std::uint32_t build_word_for(OpenThermLink& link, std::uint8_t id, std::uint32_t now_ms,
                             const ControlRequest& request) {
    RequestValues values = {
        .master_status = status_byte(grant(request.wishes, link.boiler, link.presence.is_lost(now_ms))),
        .master_id = link.settings.master_id,
        .cooling_level_percent = request.cooling_level_percent,
        .max_modulation_percent = link.settings.max_modulation_percent,
        .flow_setpoint_c = request.flow_setpoint_c,
        .room_target_c = link.room_target.target_c(),
        .room_filtered_c = request.room_filtered_c,
    };
    if (id == data_id::kDhwSetpoint) {
        values.dhw_setpoint_c =
            link.dhw_setpoint.next_value(link.settings.dhw_setpoint_c, link.dhw_boost, link.boiler, now_ms);
    } else if (id == data_id::kMaxChSetpoint) {
        values.max_ch_setpoint_c = link.ch_limit.next_value(link.settings.max_ch_setpoint_c, link.boiler);
    }
    const bool is_counted = !link.settings.repeat_max_modulation;
    const bool counts_if_heard = link.deviations.modulation_limit_counts_if_heard;
    if (id == data_id::kMaxModulation) {
        link.history.max_modulation_is_open = is_counted && counts_if_heard;
    }
    return build_word(id, values, is_counted && !counts_if_heard, link.history);
}

}  // namespace ot3::link
