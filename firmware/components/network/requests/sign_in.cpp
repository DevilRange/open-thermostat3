#include "sign_in.h"

#include <algorithm>
#include <span>
#include <utility>

#include "cut.h"
#include "ot3/json_reader.h"
#include "ot3/settings_config.h"
#include "ot3/settings_effects.h"

namespace ot3::network {

namespace {

using settings::Id;

constexpr std::string_view kSessionCookie = "otsess";
constexpr std::string_view kBearer = "Bearer ";
constexpr std::size_t kLongestBearerOfOriginal = 152;

constexpr std::uint32_t kSecondsPerDay = 86'400;
constexpr std::uint32_t kUnusedLimitS = 7 * kSecondsPerDay;
constexpr std::uint32_t kSessionLimitS = 30 * kSecondsPerDay;

constexpr std::uint32_t kFreeFailures = 4;
/// After the 5th wrong password in a row, the 6th and so on.
constexpr std::array<std::uint32_t, 6> kLocksS = {30, 60, 120, 240, 480, 900};
constexpr std::uint32_t kWrongPasswordWaitMs = 250;

/// The value of a cookie, empty if there is none with this name. The last one counts, as in the original.
std::string_view cookie_value(std::string_view cookies, std::string_view name) {
    std::string_view value;
    while (!cookies.empty()) {
        const std::string_view cookie = front_of(cookies, cookies.find(';'));
        cookies = rest_after(cookies, cookie.size() + 1);
        const std::string_view entry = rest_after(cookie, cookie.find_first_not_of(' '));
        if (entry.starts_with(name) && rest_after(entry, name.size()).starts_with('=')) {
            value = rest_after(entry, name.size() + 1);
        }
    }
    return value;
}

}  // namespace

LoginRule login_rule(const settings::Settings& settings, const WebDeviations& fixes) {
    return {
        .revision = settings.revision(),
        .on = settings::login_is_on(settings, fixes.settings),
        .hash = read_password_hash(settings.get<Id::WebAuthHash>()),
    };
}

void SignIn::take(const LoginRule& rule) {
    if (rule.revision < rule_.revision) {
        return;
    }
    if (rule.hash != rule_.hash) {
        sessions_ = {};
        wrong_ones_ = {};  // made with the old salt
    }
    rule_ = rule;
}

bool SignIn::admits(const Request& request, bool bearer_allowed, std::uint32_t now_s) {
    if (!rule_.on) {
        return true;
    }
    Session* const session = find_session(request.cookie);
    if (session != nullptr && !has_expired(*session, now_s)) {
        session->used_s = now_s;
        return true;
    }
    return bearer_allowed && accepts_bearer(request.authorization, now_s);
}

Answer SignIn::refusal(const Request& request) {
    if (request.accept.find("text/html") != std::string_view::npos) {
        return {.status = kFound, .text = "", .to_login_page = true};
    }
    return {.status = kUnauthorized, .type = ContentType::Json, .text = R"({"error":"unauthorized"})"};
}

Answer SignIn::log_in(const Request& request, std::uint32_t now_s) {
    if (!rule_.on) {
        return {};
    }
    if (is_locked(now_s)) {
        return {
            .status = kTooManyRequests,
            .type = ContentType::Json,
            .text = R"({"error":"locked"})",
            .retry_after_s = locked_until_s_ - now_s,
        };
    }
    const JsonBody body{request.body, settings::reading_with(JsonReading::SlipsAllowed, fixes_.settings)};
    if (settings::is_refused(body, fixes_.settings)) {
        return {.status = kBadRequest, .text = "Invalid body"};
    }
    const Salt salt = rule_.hash.value_or(PasswordHash{}).salt;
    const JsonValue password = find_member(body, "password");
    const bool is_text = password.type == JsonValue::Type::Text;
    const Digest digest = is_text ? digest_of(crypto_, salt, password) : digest_of(crypto_, salt, "");
    if (!is_right(digest, now_s)) {
        return {
            .status = kUnauthorized,
            .type = ContentType::Json,
            .text = R"({"error":"bad password"})",
            .wait_ms = kWrongPasswordWaitMs,
        };
    }
    return open_session(now_s);
}

Answer SignIn::log_out(const Request& request) {
    if (Session* const session = find_session(request.cookie); session != nullptr) {
        *session = {};
    }
    return {.cookie = CookieChange::Clear};
}

SignIn::Session* SignIn::find_session(std::string_view cookies) {
    Token token{};
    if (!read_hex(cookie_value(cookies, kSessionCookie), token)) {
        return nullptr;
    }
    auto* const session = std::ranges::find_if(
        sessions_, [&token](const Session& known) { return known.open && same_bytes(known.token, token); });
    return session == sessions_.end() ? nullptr : session;
}

bool SignIn::has_expired(const Session& session, std::uint32_t now_s) {
    return now_s - session.used_s >= kUnusedLimitS || now_s - session.begun_s >= kSessionLimitS;
}

SignIn::Session& SignIn::place_for_session(std::uint32_t now_s) {
    auto* const place = std::ranges::find_if(
        sessions_, [now_s](const Session& session) { return !session.open || has_expired(session, now_s); });
    return place != sessions_.end() ? *place : *std::ranges::min_element(sessions_, {}, &Session::begun_s);
}

Answer SignIn::open_session(std::uint32_t now_s) {
    Session& session = place_for_session(now_s);
    session = {.open = true, .begun_s = now_s, .used_s = now_s};
    crypto_.fill_with_random(session.token);
    Answer answer{.cookie = CookieChange::Set};
    write_hex(session.token, answer.session);
    return answer;
}

bool SignIn::accepts_bearer(std::string_view authorization, std::uint32_t now_s) {
    const std::size_t longest =
        fixes_.settings.password_length_checked ? settings::kLongestPassword : kLongestBearerOfOriginal;
    if (!authorization.starts_with(kBearer) || authorization.size() > kBearer.size() + longest || is_locked(now_s)) {
        return false;
    }
    const Salt salt = rule_.hash.value_or(PasswordHash{}).salt;
    return is_right(digest_of(crypto_, salt, rest_after(authorization, kBearer.size())), now_s);
}

bool SignIn::is_right(const Digest& digest, std::uint32_t now_s) {
    if (rule_.hash.has_value() && same_bytes(digest, rule_.hash->digest)) {
        failures_ = 0;
        return true;
    }
    if (!was_wrong_before(digest) || !fixes_.repeated_wrong_password_is_free) {
        count_failure(now_s);
    }
    return false;
}

bool SignIn::was_wrong_before(const Digest& digest) {
    // It moves to the front, the ones before its old place go back by one. If it is new, the last one falls out.
    std::optional<Digest> moving = digest;
    for (std::optional<Digest>& place : wrong_ones_) {
        std::swap(moving, place);
        if (moving == digest) {
            return true;
        }
    }
    return false;
}

void SignIn::count_failure(std::uint32_t now_s) {
    ++failures_;
    if (failures_ > kFreeFailures) {
        const std::size_t lock = std::min<std::size_t>(failures_ - kFreeFailures, kLocksS.size()) - 1;
        locked_until_s_ = now_s + std::span(kLocksS)[lock];
    }
}

}  // namespace ot3::network
