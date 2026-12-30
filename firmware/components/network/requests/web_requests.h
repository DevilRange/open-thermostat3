#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

#include "http.h"
#include "ot3/network/readings.h"
#include "ot3/network/unit.h"
#include "password.h"
#include "routes.h"
#include "sign_in.h"
#include "web_deviations.h"

namespace ot3::network {

class WifiPart;

/// Longest body of a request that is no file (spec 03c, 6).
inline constexpr std::size_t kLongestBody = 16'384;

/// Answers the requests of the pages and of other programs (spec 03c, 4). Belongs to the task of the web server, one
/// request at a time. `now_s`: seconds since the start.
class WebRequests {
public:
    /// `buffer`: for the text of one answer, at least `update::kStateTextBytes`; a longer answer is refused with 500.
    /// `readings`: for that answer too. `wifi`: for the pages; without it there is no connection.
    WebRequests(Unit& unit, Crypto& crypto, std::span<char> buffer, Readings& readings, const WebDeviations& fixes = {},
                const WifiPart* wifi = nullptr)
        : unit_(unit),
          crypto_(crypto),
          buffer_(buffer),
          readings_(readings),
          fixes_(fixes),
          wifi_(wifi),
          sign_in_(crypto, fixes) {}

    WebRequests(const WebRequests&) = delete;
    WebRequests(WebRequests&&) = delete;
    WebRequests& operator=(const WebRequests&) = delete;
    WebRequests& operator=(WebRequests&&) = delete;
    ~WebRequests() = default;

    /// The rule that holds now, before every request.
    void take(const LoginRule& rule) { sign_in_.take(rule); }

    /// True if the address belongs to answer(). Everything else is a file of the page, or nothing.
    [[nodiscard]] static bool knows(const Request& request) {
        return find_route(request.method, request.path) != nullptr;
    }
    /// False if the body must stay unread, because the request does not use it. Otherwise refuse_early() lets no body
    /// pass that is longer than kLongestBody.
    [[nodiscard]] static bool reads_body(const Request& headers);
    /// For a file of the page and for what is not in the table: the answer if the browser has to sign in first.
    [[nodiscard]] std::optional<Answer> refuse_unsigned(const Request& request, std::uint32_t now_s);
    /// Once for every request, before its body is read: the answer if it goes no further.
    [[nodiscard]] std::optional<Answer> refuse_early(const Request& headers, std::size_t body_length,
                                                     std::uint32_t now_s);
    /// Carries out a request that was not refused before. The answer stays valid until the next one.
    [[nodiscard]] Answer answer(const Request& request, std::uint32_t now_s);

    /// True if a browser may open the WebSocket. A password in the header does not count there.
    [[nodiscard]] bool admits_socket(const Request& headers, std::uint32_t now_s);
    /// Carries out a message of the WebSocket. It is lost if the main loop has no time, as in a gap of the radio. The
    /// next state shows what holds.
    void take_message(std::string_view message);

private:
    [[nodiscard]] std::optional<Answer> check_body_length(const Route& route, std::size_t length) const;
    /// Calculates the hash of a new password in this task. None for one that the settings refuse.
    [[nodiscard]] Answer answer_in_main_loop(const Route& route, const Request& request);
    [[nodiscard]] Answer answer_with_lock(const Route& route, const Request& request);
    void read(MainLoop& main);

    Unit& unit_;
    Crypto& crypto_;
    std::span<char> buffer_;
    Readings& readings_;
    WebDeviations fixes_;
    const WifiPart* wifi_;
    SignIn sign_in_;
    std::optional<PasswordHash::Text> new_password_;
    /// PushedTemperature::taken() of the room when `/api/set` was refused last, see WebDeviations::refused_value_warns.
    std::optional<std::uint32_t> taken_before_refusal_;
};

}  // namespace ot3::network
