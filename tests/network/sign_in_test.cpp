#include <doctest/doctest.h>

#include <array>
#include <string>
#include <vector>

#include "vectors.h"
#include "web_bench.h"

namespace {

using namespace ot3::test;
using ot3::json::Value;
using ot3::settings::Id;

constexpr std::uint32_t kDay = 86'400;
constexpr std::string_view kState = "/config-state";

const Value& vectors() {
    static const Value kVectors = load_vectors("03-http.json");
    return kVectors;
}

/// The recorded result of one of the runs in the list `sessions`.
const Value& session_run(std::string_view beginning) {
    for (const Value& run : vectors()["sessions"].items()) {
        if (run[0].text().starts_with(beginning)) {
            return run[1];
        }
    }
    throw std::runtime_error("no run " + std::string(beginning));
}

TEST_CASE("SHA-256 of the tests: the examples of FIPS 180-4") {
    const auto hex = [](std::string_view text) {
        std::string result(64, ' ');
        ot3::network::write_hex(sha256({text.begin(), text.end()}), result);
        return result;
    };
    CHECK(hex("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK(hex("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq") ==
          "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
}

TEST_CASE("login_needed: who may use an address while the login is on") {
    std::size_t runs = 0;
    for (const Value& run : vectors()["login_needed"].items()) {
        const std::string& path = run[2].type() == Value::Type::String ? run[2].text() : "";
        const Method method =
            run[1].type() == Value::Type::String && run[1].text() == "POST" ? Method::Post : Method::Get;
        if (ot3::network::find_route(method, path) == nullptr) {
            continue;  // names of the columns, and addresses that are files
        }
        WebBench bench(kOriginalWeb);
        bench.protect("secret");
        Request request{.method = method, .path = path, .body = method == Method::Post ? "{}" : ""};
        for (const auto& [name, value] : run[0].members()) {
            (name == "Accept"   ? request.accept
             : name == "Cookie" ? request.cookie
                                : request.authorization) = value.text();
        }
        CAPTURE(path);
        CAPTURE(request.authorization);
        CAPTURE(request.accept);
        const Answer answer = bench.send(request);
        CHECK(answer.status == run[3].integer<int>());
        CHECK(answer.to_login_page == !run[4].is_null());
        if (answer.status != 200) {
            CHECK(answer.text == run[5].text());
        }
        ++runs;
    }
    CHECK(runs == 6 * 4);  // config-state, save-config, api/set, logout
}

TEST_CASE("sessions: the oldest makes room for the 7th") {
    WebBench bench(kOriginalWeb);
    bench.protect("secret");
    std::vector<std::string> cookies;
    for (int i = 0; i < 7; ++i) {
        cookies.push_back(bench.cookie_for("secret"));
        ++bench.now_s;
    }
    const Value& expected = session_run("7 logins");
    for (std::size_t i = 0; i < cookies.size(); ++i) {
        CHECK(bench.get(kState, cookies[i]).status == expected[i].integer<int>());
    }
}

TEST_CASE("sessions: end after 7 days without use, and 30 days after the login") {
    const auto after_days = [](double days) {
        WebBench bench(kOriginalWeb);
        bench.protect("secret");
        const std::string cookie = bench.cookie_for("secret");
        bench.now_s += static_cast<std::uint32_t>(days * kDay);
        return bench.get(kState, cookie).status;
    };
    CHECK(after_days(6.99) == session_run("one session unused for 6.99").integer<int>());
    CHECK(after_days(7.01) == session_run("one session unused for 7.01").integer<int>());

    WebBench bench(kOriginalWeb);
    bench.protect("secret");
    const std::string cookie = bench.cookie_for("secret");
    const std::uint32_t begin_s = bench.now_s;
    for (const Value& use : session_run("used every 4 days").items()) {
        bench.now_s = begin_s + (use[0].integer<std::uint32_t>() * kDay);
        CHECK(bench.get(kState, cookie).status == use[1].integer<int>());
    }
}

TEST_CASE("an ended session does not come back when much more time has passed") {
    WebBench bench;
    bench.protect("secret");
    const std::string cookie = bench.cookie_for("secret");
    for (int week = 0; week < 60; ++week) {
        bench.now_s += 8 * kDay;
        CHECK(bench.get(kState, cookie).status == 401);
    }
}

TEST_CASE("sessions: logout and new password") {
    WebBench bench(kOriginalWeb);
    bench.protect("secret");
    const std::string cookie = bench.cookie_for("secret");
    const Value& around_logout = session_run("before and after logout");
    CHECK(bench.get(kState, cookie).status == around_logout[0].integer<int>());
    const Answer answer = bench.post("/logout", "", cookie);
    CHECK(answer.cookie == ot3::network::CookieChange::Clear);
    CHECK(bench.get(kState, cookie).status == around_logout[1].integer<int>());

    const Value& around_change = session_run("password changed");
    const std::string old_session = bench.cookie_for("secret");
    CHECK(bench.get(kState, old_session).status == around_change[0].integer<int>());
    CHECK(bench.post("/save-config", R"({"webAuthPass":"new"})", old_session).status == 200);
    CHECK(bench.get(kState, old_session).status == around_change[1].integer<int>());
    CHECK(bench.log_in("secret").status == around_change[2].integer<int>());
    CHECK(bench.log_in("new").status == around_change[3].integer<int>());
}

/// Another wrong password each time, unless `same`.
void check_locks(const ot3::network::WebDeviations& fixes, bool same) {
    WebBench bench(fixes);
    bench.protect("secret");
    int number = 0;
    for (const Value& step : session_run("wrong password again and again").items()) {
        CAPTURE(number);
        const Answer answer = bench.log_in(same ? "wrong" : "wrong " + std::to_string(++number));
        CHECK(answer.status == step[0].integer<int>());
        CHECK(answer.text == step[1].text());
        CHECK(answer.retry_after_s == (step[2].is_null() ? 0 : step[2].integer<std::uint32_t>()));
        CHECK(answer.wait_ms == (answer.status == 401 ? 250 : 0));
        if (!step[3].is_null()) {
            CHECK(bench.log_in("secret").status == step[3].integer<int>());
        }
        bench.now_s += answer.retry_after_s;
    }
    CHECK(bench.log_in("secret").status == 200);
}

TEST_CASE("sessions: the lock after wrong passwords") {
    check_locks(kOriginalWeb, true);
}

TEST_CASE("different wrong passwords lock as in the original, the same one again does not") {
    check_locks({}, false);

    WebBench bench;
    bench.protect("secret");
    for (int i = 0; i < 100; ++i) {
        CHECK(bench.log_in("old").status == 401);
        ++bench.now_s;
    }
    CHECK(bench.log_in("secret").status == 200);
    // Two scripts with old passwords and two typing errors: 4 different ones, no lock.
    for (int i = 0; i < 20; ++i) {
        for (const char* wrong : {"old", "older", "typo 1", "typo 2"}) {
            CHECK(bench.log_in(wrong).status == 401);
        }
    }
    CHECK(bench.log_in("secret").status == 200);
    // Five in turn are never remembered long enough: the 5th locks.
    for (const char* wrong : {"a", "b", "c", "d"}) {
        CHECK(bench.log_in(wrong).status == 401);
    }
    CHECK(bench.log_in("e").status == 401);
    CHECK(bench.log_in("secret").status == 429);
}

TEST_CASE("the wrong password that was not used for the longest time is forgotten first") {
    WebBench bench;
    bench.protect("secret");
    for (const char* wrong : {"a", "b", "c", "d", "a"}) {  // a is used again, so b is the oldest
        CHECK(bench.log_in(wrong).status == 401);
    }
    CHECK(bench.log_in("secret").status == 200);
    for (const char* wrong : {"e", "a", "c", "d", "e"}) {  // e takes the place of b and counts 1
        CHECK(bench.log_in(wrong).status == 401);
    }
    for (const char* wrong : {"b", "f", "g"}) {  // 2, 3, 4
        CHECK(bench.log_in(wrong).status == 401);
    }
    CHECK(bench.log_in("h").status == 401);  // 5
    CHECK(bench.log_in("secret").status == 429);
}

TEST_CASE("sessions: a password switch without a password") {
    const auto statuses = [](WebBench& bench) {
        return std::array{bench.get(kState).status, bench.log_in("").status, bench.log_in("x").status};
    };
    const auto recorded = [](std::string_view name) {
        const Value& run = session_run(name);
        return std::array<std::uint16_t, 3>{run[0].integer<std::uint16_t>(), run[1].integer<std::uint16_t>(),
                                            run[2].integer<std::uint16_t>()};
    };
    WebBench by_page(kOriginalWeb);
    CHECK(by_page.post("/save-config", R"({"webAuthEn":true})").status == 200);
    CHECK(statuses(by_page) == recorded("enabled without a password by /save-config"));

    WebBench by_backup(kOriginalWeb);
    by_backup.unit.values.set<Id::WebAuthEn>(true);
    CHECK(statuses(by_backup) == recorded("enabled without a password by /upload-config"));
}

TEST_CASE("B23: without a usable hash the login counts as off") {
    WebBench bench;
    bench.unit.values.set<Id::WebAuthEn>(true);
    CHECK(bench.get(kState).status == 200);
    for (const std::string& hash : {std::string(95, 'a'), std::string(97, 'a'), std::string(95, 'a') + 'g'}) {
        REQUIRE(bench.unit.values.set(Id::WebAuthHash, std::string_view(hash)));
        CHECK(bench.get(kState).status == 200);
    }
    for (const std::string& hash : {std::string(96, 'a'), std::string(96, 'A')}) {
        REQUIRE(bench.unit.values.set(Id::WebAuthHash, std::string_view(hash)));
        CHECK(bench.get(kState).status == 401);
    }
}

TEST_CASE("POST /login while the login is off: 200, whatever the body is") {
    WebBench bench(kOriginalWeb);
    for (const std::string& body : {std::string(), std::string(R"({"password":"x"})"), std::string(2000, ' ')}) {
        CHECK(bench.post("/login", body).status == 200);
    }
}

TEST_CASE("slips in the JSON of a script are taken wherever a password is read") {
    WebBench bench;
    CHECK(bench.post("/save-config", "{'webAuthEn':True,'webAuthPass':'secret',}").status == 200);
    REQUIRE(bench.unit.values.get<ot3::settings::Id::WebAuthEn>());
    CHECK(bench.get(kState).status == 401);
    CHECK(bench.post("/login", "{'password':'secret',}").status == 200);
    CHECK(bench.post("/login", R"({"password":"secret")").status == 400);
}

TEST_CASE("the WebSocket needs the cookie as well") {
    WebBench bench;
    CHECK(bench.opens_socket(""));
    bench.protect("secret");
    CHECK_FALSE(bench.opens_socket(""));
    CHECK(bench.opens_socket(bench.cookie_for("secret")));
}

TEST_CASE("the cookie among others, and cookies that are none") {
    WebBench bench;
    bench.protect("secret");
    const std::string cookie = bench.cookie_for("secret");
    CHECK(bench.get(kState, "a=b; " + cookie + "; c=d").status == 200);
    CHECK(bench.get(kState, "a=b;" + cookie).status == 200);
    CHECK(bench.get(kState, "x" + cookie).status == 401);
    CHECK(bench.get(kState, "otsess=" + std::string(32, '0') + "; " + cookie).status == 200);  // the last one counts
    CHECK(bench.get(kState, cookie + "; otsess=" + std::string(32, '0')).status == 401);
    CHECK(bench.get(kState, cookie + "0").status == 401);
    CHECK(bench.get(kState, cookie.substr(0, cookie.size() - 1)).status == 401);
    for (const char* odd : {"", ";", "otsess", "otsess=", "=;=", "   ", "otsess; otsess="}) {
        CHECK(bench.get(kState, odd).status == 401);
    }
}

TEST_CASE("web_password_bytes: the same text logs in") {
    // The file has characters that are not ASCII as escapes, which the reader of the tests does not know. The bodies
    // here are written with the escapes of JSON, which the unit resolves.
    WebBench bench;
    for (const char* password : {"abc", " a ", "\xc3\xa4", R"(\u00e4)", R"(\ud83d\ude00)", R"(\ud83dx)", R"(\ude00)",
                                 R"(a\u0000)", R"(a\u0000b)", R"(\u0000)"}) {
        CAPTURE(password);
        const std::string cookie = bench.unit.values.get<Id::WebAuthEn>() ? bench.cookie_for("same") : "";
        const std::string body = R"({"webAuthEn":true,"webAuthPass":")" + std::string(password) + "\"}";
        CHECK(bench.post("/save-config", body, cookie).status == 200);
        CHECK(bench.log_in(password).status == 200);
        CHECK(bench.post("/save-config", R"({"webAuthPass":"same"})", bench.cookie_for(password)).status == 200);
    }
}

TEST_CASE("B111: passwords of up to 241 bytes can be set and used, longer ones are refused") {
    const auto set = [](WebBench& bench, const std::string& password) {
        return bench.post("/save-config", R"({"chMin":35,"webAuthEn":true,"webAuthPass":")" + password + "\"}").status;
    };
    const auto repeated = [](std::string_view piece, int count) {
        std::string text;
        for (int i = 0; i < count; ++i) {
            text += piece;
        }
        return text;
    };
    for (const std::string& password :
         {repeated("a", 152), repeated("a", 153), repeated("a", 241), repeated(R"(\")", 121), repeated("\xc3\xa4", 120),
          repeated(R"(\u00e4)", 120)}) {
        CAPTURE(password);
        WebBench bench;
        CHECK(set(bench, password) == 200);
        CHECK(bench.log_in(password).status == 200);
        CHECK(bench.log_in(password + "x").status == 401);
    }
    for (const std::string& password : {repeated("a", 242), repeated("a", 3000), repeated(R"(\u00e4)", 121)}) {
        WebBench bench;
        CHECK(set(bench, password) == 400);
        CHECK(bench.unit.values.revision() == 0);  // nothing of the request is stored
    }
    WebBench bench;
    bench.protect("secret");
    CHECK(bench.post("/login", std::string(1536, ' ')).status != 200);
    CHECK(bench.post("/login", std::string(1537, ' ')).text == "Invalid body");
    CHECK(bench.post("/login", "").text == "Invalid body");
}

TEST_CASE("slips in the JSON of a script are taken wherever a password is read") {
    WebBench bench;
    CHECK(bench.post("/save-config", "{'webAuthEn':True,'webAuthPass':'secret',}").status == 200);
    REQUIRE(bench.unit.values.get<ot3::settings::Id::WebAuthEn>());
    CHECK(bench.get(kState).status == 401);
    CHECK(bench.post("/login", "{'password':'secret',}").status == 200);
    CHECK(bench.post("/login", R"({"password":"secret")").status == 400);
}

}  // namespace
