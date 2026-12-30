#pragma once

#include <optional>
#include <string_view>

namespace ot3::update {

/// The body of /ota-back: whether the settings that only this firmware knows are to be removed, which counts only on
/// the way to the vendor's version (F08, section 9). No body, no such member, another value: no. Nothing if the body is
/// no JSON object.
[[nodiscard]] std::optional<bool> wants_extras_removed(std::string_view body);

}  // namespace ot3::update
