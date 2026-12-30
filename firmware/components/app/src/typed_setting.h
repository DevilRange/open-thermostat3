#pragma once

#include <optional>
#include <string_view>

#include "ot3/number_text.h"
#include "ot3/settings.h"

/// Settings as words that somebody types and reads on the serial console.
namespace ot3::app {

/// The position of a switch from `on`, `enable`, `true` or `1` and their opposites. Nothing for any other word.
[[nodiscard]] std::optional<bool> switch_position(std::string_view word);

/// Stores a value as a restored backup does, with all its checks. False if it was not taken.
[[nodiscard]] bool store_typed(settings::Settings& settings, settings::Id id, std::string_view word);

/// The value as text, in `buffer` if it is a number. A password is not shown.
[[nodiscard]] std::string_view shown_setting(settings::Id id, const settings::Value& value,
                                             control::NumberBuffer& buffer);

}  // namespace ot3::app
