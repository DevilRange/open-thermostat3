#pragma once

#include <fuzzer/FuzzedDataProvider.h>

#include <cstddef>
#include <string>
#include <string_view>

namespace ot3::test {

/// Any text of up to `longest` characters, or one that is taken, with a change at one place. Without `good` no input of
/// a short run becomes a text that is taken, and everything behind that is never tried.
inline std::string some_text(FuzzedDataProvider& input, std::string_view good, std::size_t longest) {
    constexpr std::size_t kMostRemoved = 12;
    constexpr std::size_t kMostAdded = 24;
    if (input.ConsumeBool()) {
        return input.ConsumeRandomLengthString(longest);
    }
    std::string text(good);
    if (input.ConsumeBool()) {
        const std::size_t place = input.ConsumeIntegralInRange<std::size_t>(0, text.size());
        const std::size_t removed = input.ConsumeIntegralInRange<std::size_t>(0, kMostRemoved);
        text.replace(place, removed, input.ConsumeRandomLengthString(kMostAdded));
    }
    return text;
}

}  // namespace ot3::test
