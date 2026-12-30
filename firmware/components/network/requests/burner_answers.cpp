#include "ot3/burner_report.h"
#include "state_answers.h"

/// What burner protection (F05) tells the page: docs/features/F05-burner-protection.md, "Web page". The times are
/// seconds from now, because the page may have no clock in common with the unit. What does not apply is left out.
namespace ot3::network {

namespace {

using control::BurnerPhase;
using control::BurnerReport;
using control::PauseReason;

constexpr std::uint32_t seconds_between(std::uint32_t earlier_s, std::uint32_t later_s) {
    return later_s > earlier_s ? later_s - earlier_s : 0;
}

bool is_on(const Readings& readings) {
    return readings.burner_protection != nullptr && readings.burner_protection->is_on;
}

/// The fields that the pause of now and one that is over have in common. Without the PID both temperatures are
/// missing.
void write_reason(JsonPrinter& json, PauseReason reason, control::BurnEnd burn_ended_by, std::uint16_t burn_minutes) {
    json.text("reason", text_of(reason));
    if (reason == PauseReason::LastBurn) {
        json.whole("burn_minutes", burn_minutes);
        json.text("burn_ended_by", text_of(burn_ended_by));
    }
}

void write_demand(JsonPrinter& json, std::int16_t asks_tenths_c, std::int16_t starts_at_tenths_c) {
    if (starts_at_tenths_c != 0) {
        json.number("asks_c", control::degrees(asks_tenths_c));
        json.number("starts_at_c", control::degrees(starts_at_tenths_c));
    }
}

void write_pause(JsonPrinter& json, const BurnerReport& report) {
    const control::PauseNow& pause = report.pause;
    json.whole("until_left_s", seconds_between(report.now_s, pause.until_s));
    json.text("until_is", text_of(pause.until_is));
    if (report.phase == BurnerPhase::Resting) {
        json.whole("rest_left_s", seconds_between(report.now_s, pause.rest_until_s));
    }
    write_reason(json, pause.reason, pause.burn_ended_by, pause.burn_minutes);
    write_demand(json, pause.asks_tenths_c, pause.starts_at_tenths_c);
    json.number("room_limit_c", control::degrees(pause.room_limit_tenths_c));
}

[[gnu::noinline]] void write_now(JsonPrinter& json, std::string_view name, const BurnerReport& report) {
    json.open_object(name);
    json.text("phase", text_of(report.phase));
    if (report.hint != control::BurnerHint::None) {
        json.text("hint", text_of(report.hint));
    }
    if (report.phase != BurnerPhase::Ready) {
        json.whole("since_s", seconds_between(report.since_s, report.now_s));
    }
    if (report.phase == BurnerPhase::Resting || report.phase == BurnerPhase::Waiting) {
        write_pause(json, report);
    }
    if (report.phase == BurnerPhase::SteppedAside) {
        json.text("stepped_aside_because", text_of(report.aside));
        if (report.aside == control::AsideCase::RoomCoolsTooFast) {
            json.whole("aside_left_s", seconds_between(report.now_s, report.aside_until_s));
        }
    }
    json.close_object();
}

/// The burns are counted while the protection is off too, so that both can be compared. Its pauses are its own.
[[gnu::noinline]] void write_day(JsonPrinter& json, const BurnerReport& report) {
    const control::BurnerDay& day = report.day;
    json.open_object("day");
    json.whole("hours", day.hours);
    if (report.is_on) {
        json.whole("pauses", day.pauses);
        json.whole("paused_minutes", day.paused_minutes);
    }
    json.whole("heating_starts", day.heating_starts);
    if (day.heating_starts != 0) {
        json.whole("burn_average_minutes", day.burn_average_minutes);
    }
    json.close_object();
}

[[gnu::noinline]] void write_event(JsonPrinter& json, const control::PauseRecord& event, std::uint32_t now_s) {
    json.open_object();
    json.whole("ago_s", seconds_between(event.start_s, now_s));
    json.whole("held_minutes", event.held_minutes);
    write_reason(json, event.reason, event.burn_ended_by, event.burn_minutes);
    write_demand(json, event.asks_tenths_c, event.starts_at_tenths_c);
    json.text("end", text_of(event.end));
    if (event.end == control::PauseEnd::SteppedAside) {
        json.text("case", text_of(event.aside));
    }
    json.close_object();
}

}  // namespace

void write_burner_now(JsonPrinter& json, const Readings& readings) {
    if (is_on(readings)) {
        write_now(json, "burnerProtectionNow", *readings.burner_protection);
    }
}

void write_burner_protection(JsonPrinter& json, const Settings& /*settings*/, const Readings& readings) {
    if (readings.burner_protection == nullptr || readings.reduced_start.active) {
        return;  // nothing is counted, and a 0 would be wrong
    }
    const BurnerReport& report = *readings.burner_protection;
    if (!report.is_on) {
        write_day(json, report);
        return;
    }
    write_now(json, "now", report);
    write_day(json, report);
    json.open_list("events");
    for (const control::PauseRecord& event : last_pauses(report)) {
        write_event(json, event, report.now_s);
    }
    json.close_list();
}

}  // namespace ot3::network
