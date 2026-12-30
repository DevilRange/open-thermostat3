#include "burner_log.h"

#include <esp_log.h>

namespace ot3::app {
namespace {

using control::BurnerPhase;
using control::PauseEnd;
using screen::LineText;

LineText line_of_begin(const control::BurnerReport& report) {
    const bool is_resting = report.phase == BurnerPhase::Resting;
    LineText line;
    line.append("Burner protection: heating ").append(is_resting ? "rests" : "waits");
    line.append(", at most ").append_whole(minutes_left(report)).append(" min (");
    if (!is_resting) {
        // Also after a burn: what counts is why it waits now.
        line.append(text_of(control::PauseReason::LowDemand)).append(")");
        return line;
    }
    line.append(text_of(control::PauseReason::LastBurn)).append(" ");
    if (report.pause.burn_minutes == 0) {
        line.append("under 1");
    } else {
        line.append_whole(report.pause.burn_minutes);
    }
    line.append(" min, ended by the ").append(text_of(report.pause.burn_ended_by)).append(")");
    return line;
}

LineText line_of_end(const control::PauseRecord& pause) {
    // These two do not mean that heating goes on.
    const bool may_stay_off = pause.end == PauseEnd::NoDemand || pause.end == PauseEnd::SteppedAside;
    LineText line;
    line.append("Burner protection: ").append(may_stay_off ? "pause over" : "heating again");
    line.append(" after ").append_whole(pause.held_minutes).append(" min (").append(text_of(pause.end));
    if (pause.end == PauseEnd::SteppedAside) {
        line.append(": ").append(text_of(pause.aside));
    }
    line.append(")");
    return line;
}

LineText line_of_day_aside(float too_cool_k) {
    LineText line;
    line.append("Burner protection: left alone for 24 h, the room got ").append_decimal(too_cool_k, 1);
    line.append(" K too cool after a pause");
    return line;
}

}  // namespace

LineText BurnerLog::follow(const control::BurnerReport& report, float too_cool_k) {
    const bool holds_back = report.phase == BurnerPhase::Resting || report.phase == BurnerPhase::Waiting;
    if (is_paused_ && (!holds_back || report.since_s != pause_start_s_)) {
        // If the next pause runs already, its line comes with the next copy.
        is_paused_ = false;
        const control::PauseRecord& last = report.pauses.front();
        return report.pause_count > 0 && last.start_s == pause_start_s_ ? line_of_end(last) : LineText();
    }
    if (holds_back && !is_paused_) {
        is_paused_ = true;
        pause_start_s_ = report.since_s;
        return line_of_begin(report);
    }
    // Another reason can stand before it for a time; the day goes on meanwhile and is not told again.
    constexpr std::uint32_t kSameEndS = 60;
    const bool is_day_aside = report.is_on && report.aside == control::AsideCase::RoomCoolsTooFast;
    if (is_day_aside && report.aside_until_s > aside_until_s_ + kSameEndS) {
        aside_until_s_ = report.aside_until_s;
        return line_of_day_aside(too_cool_k);
    }
    return {};
}

void BurnerLog::pass(const BoilerPart& boiler, control::BurnerReport& report) {
    boiler.read_burner_report(report);
    const BoilerState state = boiler.state();  // after the report, so that it is not of an older pass
    if (const LineText line = follow(report, state.room_target_c - state.room_filtered_c); !line.view().empty()) {
        ESP_LOGI("burner", "%s", line.c_str());
    }
}

}  // namespace ot3::app
