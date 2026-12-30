#include "ot3/update/back_order.h"

#include "ot3/json_reader.h"

namespace ot3::update {

namespace {

constexpr JsonReading kReading = JsonReading::SlipsAllowed;  // as for the other requests of ours

// Not inlined, to keep the stack of the test builds small.
[[gnu::noinline]] bool is_object(std::string_view body) {
    return JsonCursor(body, kReading).take('{') && is_json(body, kReading);
}

}  // namespace

std::optional<bool> wants_extras_removed(std::string_view body) {
    if (body.empty()) {
        return false;
    }
    if (!is_object(body)) {
        return std::nullopt;
    }
    return flag_of(find_member({.text = body, .reading = kReading}, "removeExtras")).value_or(false);
}

}  // namespace ot3::update
