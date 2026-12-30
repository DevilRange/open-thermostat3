#pragma once
#include "ot3/screen/corrections.h"
#include "ot3/screen/line_text.h"
#include "ot3/screen/view.h"

namespace ot3::screen {

// All lines of the page "System Info" (specs/05d-screen-design.md, section 14).
[[nodiscard]] LineText system_info(const View& view, const Corrections& corrections);

}  // namespace ot3::screen
