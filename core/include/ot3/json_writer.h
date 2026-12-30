#pragma once

#include <cstddef>
#include <optional>
#include <span>

#include "ot3/json_reader.h"

namespace ot3 {

/// Writes a value anew and returns the length, as the original stores a schedule that was sent as an object: no blanks,
/// double quotes, escapes resolved, 21.50 as 21.5, and of equal names in an object one member, at the place of the
/// first with the value of the last. A broken value ends where it is broken; what is open there is closed.
/// Nothing if the text does not fit, or if an object has more than 64 names (a schedule needs 7). `reading`: how the
/// body was read from which the value is; the slips allowed there are not written.
[[nodiscard]] std::optional<std::size_t> write_compact(const JsonValue& value, std::span<char> target,
                                                       JsonReading reading);

}  // namespace ot3
