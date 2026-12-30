#pragma once

#include "ot3/network/readings.h"
#include "ot3/trouble.h"

namespace ot3::network {

/// `c_error` and `uiError` (spec 03c, 4.7): the first error that applies, or an empty text.
[[nodiscard]] TroubleLine error_text(const Readings& readings);

}  // namespace ot3::network
