#pragma once

#include <initializer_list>
#include <span>
#include <string_view>

namespace ot3::network {

/// Puts the pieces one after the other into `target`. What does not fit is cut off.
[[nodiscard]] std::string_view compose(std::span<char> target, std::initializer_list<std::string_view> pieces);

}  // namespace ot3::network
