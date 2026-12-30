#include "ot3/mqtt_burner.h"

#include <array>
#include <chrono>
#include <cstdlib>
#include <string_view>

#include "ot3/control_settings.h"

namespace ot3::mqtt {

namespace {

using control::AsideCase;
using control::BurnerPhase;
using control::BurnerReport;
using control::PauseReason;

constexpr std::string_view kObject = "burnerProtectionNow";

/// The state of a sensor that has none is `None`. After the way back to the original the object is missing.
constexpr std::string_view kPhaseTemplate =
    "{{ (value_json.burnerProtectionNow | default({})).phase | default(none) }}";
constexpr std::string_view kAttributesTemplate =
    "{{ dict((value_json.burnerProtectionNow | default({})).items() | rejectattr(0, 'eq', 'phase')) | tojson }}";
constexpr std::string_view kEndTemplate = "{{ (value_json.burnerProtectionNow | default({})).until | default(none) }}";

constexpr std::array kPhases = {
    BurnerPhase::Ready,
    BurnerPhase::Resting,
    BurnerPhase::Waiting,
    BurnerPhase::SteppedAside,
};

struct BurnerSensor {
    std::string_view object;
    std::string_view name;
    std::string_view device_class;
    std::string_view value_template;
};
constexpr BurnerSensor kPhase{
    .object = kBurnerPhaseObject,
    .name = "Burner protection",
    .device_class = "enum",
    .value_template = kPhaseTemplate,
};
constexpr BurnerSensor kEnd{
    .object = kBurnerEndObject,
    .name = "Heating pause ends at the latest",
    .device_class = "timestamp",
    .value_template = kEndTemplate,
};

using Moment = std::optional<std::int64_t>;  ///< Unix time

/// Tells a second of the report as Unix time. Nothing if it does not apply or there is no clock; a small move is not
/// told.
[[gnu::noinline]] void tell_moment(Moment& told, bool applies, const BurnerReport& report, std::uint32_t report_s,
                                   const Moment& unix_s) {
    constexpr std::int64_t kSmallestMoveS = 30;
    if (!applies || !unix_s.has_value()) {
        told.reset();
        return;
    }
    const std::int64_t computed = *unix_s + std::int64_t{report_s} - std::int64_t{report.now_s};
    if (!told.has_value() || std::abs(computed - *told) > kSmallestMoveS) {
        told = computed;
    }
}

/// The room got too cool after two rests: the only reason for stepping aside whose end is told.
bool is_day_aside(const BurnerReport& report) {
    return report.is_on && report.phase == BurnerPhase::SteppedAside && report.aside == AsideCase::RoomCoolsTooFast;
}

// Functions marked noinline keep their stack frames apart, so that the frames of a message do not add up in one.

[[gnu::noinline]] std::chrono::year_month_day date_of(std::int64_t unix_s) {
    return std::chrono::floor<std::chrono::days>(std::chrono::sys_seconds(std::chrono::seconds(unix_s)));
}

void put_two_digits(TextWriter& text, std::int64_t number, std::string_view behind) {
    constexpr std::int64_t kTen = 10;
    if (number < kTen) {
        text.put('0');
    }
    text.put_whole(number);
    text.put(behind);
}

[[gnu::noinline]] void put_date(TextWriter& text, const std::chrono::year_month_day& date) {
    text.put_whole(static_cast<int>(date.year()));
    text.put('-');
    put_two_digits(text, static_cast<unsigned>(date.month()), "-");
    put_two_digits(text, static_cast<unsigned>(date.day()), "T");
}

[[gnu::noinline]] void put_time(TextWriter& text, std::int64_t unix_s) {
    constexpr std::int64_t kMinuteS = 60;
    constexpr std::int64_t kHourS = 3600;
    constexpr std::int64_t kDayS = 86'400;
    const std::int64_t of_day_s = unix_s % kDayS;  // never negative: the clock is known, so it is after 1970
    put_two_digits(text, of_day_s / kHourS, ":");
    put_two_digits(text, (of_day_s % kHourS) / kMinuteS, ":");
    put_two_digits(text, of_day_s % kMinuteS, "+00:00");
}

/// "2026-12-30T14:30:00+00:00". The interface of Home Assistant shows a text of this form in the user's time.
[[gnu::noinline]] void write_moment(JsonWriter& json, std::string_view name, const Moment& moment) {
    constexpr std::size_t kRoom = 32;
    json.name(name);
    if (!moment.has_value()) {
        json.null();
        return;
    }
    std::array<char, kRoom> room{};
    TextWriter text(room);
    put_date(text, date_of(*moment));
    put_time(text, *moment);
    json.text(text.text().value_or(""));
}

[[gnu::noinline]] void write_word(JsonWriter& json, std::string_view name, std::string_view word) {
    if (!word.empty()) {
        json.name(name).text(word);
    }
}

[[gnu::noinline]] void write_tenths(JsonWriter& json, std::string_view name, std::int16_t tenths_c) {
    json.name(name).number(control::degrees(tenths_c));
}

/// What the PID asked for at the start of the pause: a value that runs would make a new row in the recorder each time.
[[gnu::noinline]] void write_pause(JsonWriter& json, const control::PauseNow& pause) {
    write_word(json, "until_is", text_of(pause.until_is));
    write_word(json, "reason", text_of(pause.reason));
    if (pause.reason == PauseReason::LastBurn) {
        json.name("burn_minutes").whole(pause.burn_minutes);
        write_word(json, "burn_ended_by", text_of(pause.burn_ended_by));
    }
    if (pause.starts_at_tenths_c != 0) {
        write_tenths(json, "asks_c", pause.asked_at_start_tenths_c);
        write_tenths(json, "starts_at_c", pause.starts_at_tenths_c);
    }
    write_tenths(json, "room_limit_c", pause.room_limit_tenths_c);
}

[[gnu::noinline]] void write_last_pause(JsonWriter& json, const BurnerReport& report) {
    if (report.pause_count != 0) {
        const control::PauseRecord& last = report.pauses.front();
        write_word(json, "last_end", text_of(last.end));
        json.name("last_minutes").whole(last.held_minutes);
    }
}

[[gnu::noinline]] void write_day(JsonWriter& json, const control::BurnerDay& day) {
    json.name("hours").whole(day.hours);
    json.name("pauses_24h").whole(day.pauses);
    json.name("paused_minutes_24h").whole(day.paused_minutes);
    json.name("heating_starts_24h").whole(day.heating_starts);
    if (day.heating_starts != 0) {
        json.name("burn_average_minutes_24h").whole(day.burn_average_minutes);
    }
}

[[gnu::noinline]] void write_state_topic(Announcement& out, std::string_view key, const Topics& topics) {
    out.topic(key, topics.state());
}

/// As the other sensors, but without the category of the diagnostic ones.
[[gnu::noinline]] void write_sensor(Announcement& out, const BurnerSensor& sensor, const Topics& topics,
                                    std::uint32_t expire_after_s) {
    out.availability(Group::Climate);
    out.flag("enabled_by_default", true);
    out.text("device_class", sensor.device_class);
    out.text("name", sensor.name);
    write_state_topic(out, "state_topic", topics);
    out.text("value_template", sensor.value_template);
    out.ids(kDevicePrefix, "_", sensor.object);
    out.member("expire_after").whole(expire_after_s);
}

}  // namespace

bool tells_burner_protection(const settings::Settings& settings) {
    const std::uint8_t level = settings.get<settings::Id::BurnerProt>();
    return level != 0 && level <= control::BurnerProtectionSettings::kHighestLevel;
}

BurnerTimes BurnerClock::tell(const BurnerReport& report, const std::optional<std::int64_t>& unix_s) {
    const bool has_pause = is_paused(report);
    const bool is_resting = has_pause && report.phase == BurnerPhase::Resting;
    tell_moment(told_.until_s, has_pause, report, report.pause.until_s, unix_s);
    tell_moment(told_.rest_until_s, is_resting, report, report.pause.rest_until_s, unix_s);
    tell_moment(told_.aside_until_s, is_day_aside(report), report, report.aside_until_s, unix_s);
    return told_;
}

void write_burner_protection(JsonWriter& json, const BurnerReport& report, const BurnerTimes& times) {
    const bool has_pause = is_paused(report);
    const bool is_aside = report.phase == BurnerPhase::SteppedAside;
    json.name(kObject).open('{');
    write_word(json, "phase", text_of(has_pause || is_aside ? report.phase : BurnerPhase::Ready));
    write_moment(json, "until", times.until_s);
    write_moment(json, "rest_until", times.rest_until_s);
    if (has_pause) {
        write_pause(json, report.pause);
    }
    if (is_aside) {
        write_word(json, "stepped_aside_because", text_of(report.aside));
    }
    if (is_day_aside(report)) {
        write_moment(json, "aside_until", times.aside_until_s);
    }
    write_word(json, "hint", text_of(report.hint));
    write_last_pause(json, report);
    write_day(json, report.day);
    json.close('}');
}

void write_burner_phase(Announcement& out, const Topics& topics, std::uint32_t expire_after_s) {
    write_sensor(out, kPhase, topics, expire_after_s);
    JsonWriter& options = out.member("options");
    options.open('[');
    for (const BurnerPhase phase : kPhases) {
        options.text(text_of(phase));
    }
    options.close(']');
    write_state_topic(out, "json_attributes_topic", topics);
    out.text("json_attributes_template", kAttributesTemplate);
}

void write_burner_end(Announcement& out, const Topics& topics, std::uint32_t expire_after_s) {
    write_sensor(out, kEnd, topics, expire_after_s);
}

}  // namespace ot3::mqtt
