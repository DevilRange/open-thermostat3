#pragma once

#include <cstdio>
#include <cstdlib>
#include <source_location>

namespace ot3::test {

/// Ends a fuzz run at a broken rule, so that the input is kept.
inline void require(bool rule, const std::source_location& where = std::source_location::current()) {
    if (!rule) {
        (void)std::fprintf(stderr, "broken rule: %s:%u\n", where.file_name(), static_cast<unsigned>(where.line()));
        std::abort();
    }
}

}  // namespace ot3::test
