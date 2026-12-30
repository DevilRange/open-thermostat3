#pragma once

#include <doctest/doctest.h>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "web_requests.h"
#include "web_unit.h"

namespace ot3::test {

using network::Answer;
using network::Method;
using network::Request;

/// The web server without a network. An answer is valid until the next request.
class WebBench {
public:
    explicit WebBench(const network::WebDeviations& fixes = {}, std::size_t buffer_size = 24'576)
        : unit(fixes.request_errors_are_400 ? Deviations{} : as_the_original()),
          buffer_(buffer_size),
          web_(unit, crypto, buffer_, readings_, fixes),
          fixes_(fixes) {}

    Answer send(Request request) {
        web_.take(network::login_rule(unit.values, fixes_));
        const std::string_view body = request.body;
        request.body = {};
        if (const auto refusal = web_.refuse_early(request, body.size(), now_s)) {
            return *refusal;
        }
        request.body = body;
        return web_.answer(request, now_s);
    }
    Answer get(std::string_view path, std::string_view cookie = {}) { return send({.path = path, .cookie = cookie}); }
    Answer post(std::string_view path, std::string_view body, std::string_view cookie = {}) {
        return send({.method = Method::Post, .path = path, .cookie = cookie, .body = body});
    }

    /// True if the server would read a body of this length.
    bool reads_body(const Request& headers, std::size_t length) {
        web_.take(network::login_rule(unit.values, fixes_));
        return !web_.refuse_early(headers, length, now_s).has_value() && network::WebRequests::reads_body(headers);
    }

    void message(std::string_view text) { web_.take_message(text); }
    bool opens_socket(std::string_view cookie) {
        web_.take(network::login_rule(unit.values, fixes_));
        return web_.admits_socket({.path = "/ws", .cookie = cookie}, now_s);
    }

    /// Nothing: the browser gets the file.
    std::optional<Answer> refuse_unsigned(const Request& request) {
        web_.take(network::login_rule(unit.values, fixes_));
        return web_.refuse_unsigned(request, now_s);
    }

    /// Sets a password as the page does.
    void protect(const std::string& password) {
        const std::string body = R"({"webAuthEn":true,"webAuthPass":")" + password + "\"}";
        REQUIRE(post("/save-config", body).status == 200);
        REQUIRE(unit.values.get<settings::Id::WebAuthEn>());
    }
    Answer log_in(const std::string& password) {
        login_body_ = R"({"password":")" + password + "\"}";
        return post("/login", login_body_);
    }
    /// Logs in and returns the cookie.
    std::string cookie_for(const std::string& password) {
        const Answer answer = log_in(password);
        REQUIRE(answer.status == 200);
        REQUIRE(answer.cookie == network::CookieChange::Set);
        return "otsess=" + std::string(answer.session.data(), answer.session.size());
    }

    TestUnit unit;
    TestCrypto crypto;
    std::uint32_t now_s = 100;

private:
    std::vector<char> buffer_;
    network::Readings readings_;
    network::WebRequests web_;
    network::WebDeviations fixes_;
    std::string login_body_;
};

}  // namespace ot3::test
