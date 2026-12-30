#include "ot3/not_taken.h"

#include <algorithm>
#include <cstddef>
#include <span>

namespace ot3::settings {

void NotTaken::note(const char* name, const JsonValue& sent, bool taken) {
    if (taken || sent.type == JsonValue::Type::Null) {
        return;
    }
    if (count_ < kNamed) {
        const std::span named(names_);
        named[count_] = name;
    }
    ++count_;
}

std::span<const char* const> NotTaken::names() const {
    return std::span(names_).first(std::min<std::size_t>(count_, kNamed));
}

}  // namespace ot3::settings
