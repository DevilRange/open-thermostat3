#include "ot3/ot_presence.h"

#include "ot3/elapsed.h"

namespace ot3::link {

namespace {

constexpr std::uint32_t kConnectionShownMs = 1149;
constexpr std::uint32_t kSecondMs = 1000;

}  // namespace

std::string_view text_of(Connection connection) {
    switch (connection) {
        case Connection::Ok:
            return "OK";
        case Connection::Fault:
            return "Fault";
        case Connection::None:
            break;
    }
    return "No connection";
}

void BoilerPresence::on_answer(std::uint32_t now_ms) {
    last_answer_ms_ = now_ms;
    has_answered_ = true;
    is_known_lost_ = false;
}

void BoilerPresence::update(std::uint32_t now_ms) {
    if (lost_until_answered_ && is_lost(now_ms)) {
        is_known_lost_ = true;
    }
}

bool BoilerPresence::is_lost(std::uint32_t now_ms) const {
    return is_known_lost_ || age_ms(now_ms) > lost_after_s_ * kSecondMs;
}

Connection BoilerPresence::connection(std::uint32_t now_ms, bool boiler_fault) const {
    if (!has_answered_ || is_lost(now_ms) || age_ms(now_ms) > kConnectionShownMs) {
        return Connection::None;
    }
    return boiler_fault ? Connection::Fault : Connection::Ok;
}

/// An answer can carry a time stamp just after the one of the pass. It is new then, not 49.7 days old: without this the
/// loss would be remembered until the next answer. The original remembers nothing, so there it lasts one pass.
std::uint32_t BoilerPresence::age_ms(std::uint32_t now_ms) const {
    return lost_until_answered_ ? stamp_age_ms(now_ms, last_answer_ms_) : elapsed_ms(now_ms, last_answer_ms_);
}

}  // namespace ot3::link
