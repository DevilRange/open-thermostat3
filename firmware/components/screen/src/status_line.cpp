#include "ot3/screen/status_line.h"

#include "texts.h"

namespace ot3::screen {
namespace {

[[nodiscard]] bool is_held_back(const View& view) {
    return !view.pause.phase.empty() && view.heating.mode == HeatingMode::Heat &&
           view.boiler.activity == texts::kNothingDone;
}

void append_pause(LineText& text, const PauseView& pause) {
    text.append(pause.phase);
    if (pause.minutes_left.has_value()) {
        text.append(texts::kAtMost).append_whole(*pause.minutes_left).append(texts::kMinutes);
    }
}

}  // namespace

StatusLine heating_status(const View& view) {
    StatusLine line;
    line.is_error = !view.system.trouble.empty();
    if (line.is_error) {
        line.text.append(view.system.trouble);
        return line;
    }
    line.is_pause = is_held_back(view);
    if (line.is_pause) {
        append_pause(line.text, view.pause);
    } else {
        line.text.append(view.boiler.activity);
    }
    return line;
}

LineText pause_reason(const PauseView& pause) {
    constexpr std::uint16_t kTooLongToFit = 100;
    LineText text;
    text.append(texts::kBurnerProtection);
    if (pause.reason.empty() || pause.last_burn_min >= kTooLongToFit) {
        return text;
    }
    text.append(texts::kBefore).append(pause.reason);
    if (pause.last_burn_min == 0) {
        text.append(texts::kUnderOneMinute);
    } else if (pause.last_burn_min.has_value()) {
        text.append(" ").append_whole(*pause.last_burn_min).append(texts::kMinutes);
    }
    return text;
}

}  // namespace ot3::screen
