#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

#include "http.h"
#include "ot3/settings.h"
#include "password.h"
#include "web_deviations.h"

namespace ot3::network {

/// Whether the page asks for a password, as the settings say.
struct LoginRule {
    std::uint32_t revision = 0;  ///< of the settings; an older rule never replaces a newer one
    bool on = false;
    std::optional<PasswordHash> hash;  ///< nothing: nobody can log in
};
[[nodiscard]] LoginRule login_rule(const settings::Settings& settings, const WebDeviations& fixes);

/// Longest body of `/login`. Room for the longest password with every character written as an escape (B111).
inline constexpr std::size_t kLongestLoginBody = 1536;
inline constexpr std::size_t kLongestLoginBodyOfOriginal = 256;

/// Sessions, passwords and the lock after wrong ones (spec 03c, 4.6). Belongs to the task of the web server. All times
/// are seconds since the start of the unit; they do not wrap in 136 years.
class SignIn {
public:
    SignIn(Crypto& crypto, const WebDeviations& fixes) : crypto_(crypto), fixes_(fixes) {}
    SignIn(const SignIn&) = delete;
    SignIn(SignIn&&) = delete;
    SignIn& operator=(const SignIn&) = delete;
    SignIn& operator=(SignIn&&) = delete;
    ~SignIn() = default;

    /// The rule that holds now. A new password ends all sessions.
    void take(const LoginRule& rule);

    [[nodiscard]] bool is_on() const { return rule_.on; }

    /// True if the request may go on. `bearer_allowed`: the password in the header `Authorization` counts too.
    [[nodiscard]] bool admits(const Request& request, bool bearer_allowed, std::uint32_t now_s);
    /// The answer for a request that may not: the login page for a browser that wants a page.
    [[nodiscard]] static Answer refusal(const Request& request);

    /// `POST /login`. The length of the body has been checked.
    [[nodiscard]] Answer log_in(const Request& request, std::uint32_t now_s);
    /// `POST /logout`
    [[nodiscard]] Answer log_out(const Request& request);

private:
    using Token = std::array<std::uint8_t, kSessionLength / 2>;
    struct Session {
        bool open = false;
        Token token{};
        std::uint32_t begun_s = 0;
        std::uint32_t used_s = 0;
    };

    [[nodiscard]] Session* find_session(std::string_view cookies);
    [[nodiscard]] static bool has_expired(const Session& session, std::uint32_t now_s);
    /// A free place, else that of the oldest session.
    [[nodiscard]] Session& place_for_session(std::uint32_t now_s);
    [[nodiscard]] Answer open_session(std::uint32_t now_s);

    [[nodiscard]] bool is_locked(std::uint32_t now_s) const { return now_s < locked_until_s_; }
    [[nodiscard]] bool accepts_bearer(std::string_view authorization, std::uint32_t now_s);
    /// True if the password is right. Not to be asked during a lock.
    [[nodiscard]] bool is_right(const Digest& digest, std::uint32_t now_s);
    /// True if it is one of the last different wrong ones. Remembers it in any case.
    [[nodiscard]] bool was_wrong_before(const Digest& digest);
    void count_failure(std::uint32_t now_s);

    static constexpr std::size_t kMostSessions = 6;
    static constexpr std::size_t kRememberedPasswords = 4;

    Crypto& crypto_;
    WebDeviations fixes_;
    LoginRule rule_;
    std::array<Session, kMostSessions> sessions_{};
    std::uint32_t failures_ = 0;  // in a row
    std::uint32_t locked_until_s_ = 0;
    std::array<std::optional<Digest>, kRememberedPasswords> wrong_ones_{};  // the one used last comes first
};

}  // namespace ot3::network
