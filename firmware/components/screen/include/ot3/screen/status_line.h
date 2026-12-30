#pragma once
#include "ot3/screen/line_text.h"
#include "ot3/screen/view.h"

namespace ot3::screen {

struct StatusLine {
    LineText text;
    bool is_error = false;
    bool is_pause = false;  // of the burner protection
};

// The line above the large number of the heating page: the first error that applies, otherwise what the heating does
// (05d, 6), otherwise how long the burner protection holds it back (F05).
[[nodiscard]] StatusLine heating_status(const View& view);
// The small line above it, only during a pause. A call of its own, so that the two texts need not be on the stack at
// the same time.
[[nodiscard]] LineText pause_reason(const PauseView& pause);

}  // namespace ot3::screen
