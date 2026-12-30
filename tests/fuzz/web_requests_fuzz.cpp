// Everything that anybody in the home network can send to the web server: addresses, headers, bodies, messages of the
// WebSocket and the data of the set-up page.
#include <fuzzer/FuzzedDataProvider.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

#include "accepted.h"
#include "fuzz_check.h"
#include "ot3/json_reader.h"
#include "ot3/update/state_text.h"
#include "portal_requests.h"
#include "some_text.h"
#include "web_unit.h"

namespace {

using namespace ot3::test;
using ot3::network::Answer;
using ot3::network::ContentType;
using ot3::network::Method;
using ot3::network::Request;
using ot3::settings::Id;

Accepted setting_changed("setting changed by a request");
Accepted message_taken("setting changed by a message of the WebSocket");
Accepted hold_wished("hold wished for");
Accepted login_done("signed in");
Accepted signed_in_request("request with a session taken");

struct Known {
    const char* path;
    const char* good_body = "";  ///< one that is taken
};
constexpr std::array<Known, 30> kKnown = {{
    {"/config-state"},
    {"/schedule-state"},
    {"/sensor-config-state"},
    {"/system-status"},
    {"/system-data"},
    {"/algo-state"},
    {"/wifi-state"},
    {"/last-scan-results"},
    {"/download-config"},
    {"/config-thermostat-state"},
    {"/ota-progress"},
    {"/save-config", R"({"chMin":37,"chMax":56,"pidKp":20,"mqttUser":"name"})"},
    {"/save-config", R"({"webAuthEn":true,"webAuthPass":"secret"})"},
    {"/save-sensor-config", R"({"mode":"MQTT"})"},
    {"/save-schedule", R"({"skd":{"mo":[{"t":"07:00","v":21},{"t":"22:30","v":16.5}]},"skd_en":true})"},
    {"/save-member-id", R"({"memberId":7})"},
    {"/hold", R"({"mode":"away","temp":15.5,"minutes":90})"},
    {"/upload-config", R"({"chMode":"heat","roomSp":21.5})"},
    {"/reset-config"},
    {"/save-max-mod-level", R"({"maxRelModLevel":60,"loopMaxRelModLevel":true})"},
    {"/api/set", R"({"roomTemp":20})"},
    {"/pid-ierr", R"({"ierr":42})"},
    {"/algo-action", R"({"action":"calibrate"})"},
    {"/extras-seen", R"({"reset":true})"},
    {"/start-scan"},
    {"/restart"},
    {"/reset-wifi"},
    {"/login", R"({"password":"secret"})"},
    {"/logout"},
    {"/unknown"},
}};
constexpr std::array<const char*, 4> kGoodMessages = {"c_mode=heat", "w_mode=off", "c_target=21.5", "w_target=45"};
constexpr std::size_t kLongestText = 600;

bool is_free(std::string_view path) {
    return path == "/login" || path == "/logout" || path == "/unknown";
}

/// The digits of a session may be written in both ways.
std::string in_small_letters(std::string_view text) {
    std::string small(text);
    for (char& letter : small) {
        letter = letter >= 'A' && letter <= 'Z' ? static_cast<char>(letter - 'A' + 'a') : letter;
    }
    return small;
}

/// The answer lies in the buffer or is a fixed text, and JSON is complete.
void check(const Answer& answer) {
    require(answer.status >= 200 && answer.status <= 503);
    if (answer.type == ContentType::Json) {
        require(ot3::is_json(answer.text, ot3::JsonReading::AsTheOriginal));
    }
}

/// Sets a password and signs in. Random requests hardly ever do both and then use the session.
std::string sign_in(ot3::network::WebRequests& web, TestUnit& unit, std::uint32_t now_s) {
    Request request;
    request.method = Method::Post;
    request.path = "/save-config";
    request.body = R"({"webAuthEn":true,"webAuthPass":"secret"})";
    require(web.answer(request, now_s).status == 200);
    web.take(ot3::network::login_rule(unit.values, {}));
    request.path = "/login";
    request.body = R"({"password":"secret"})";
    const Answer answer = web.answer(request, now_s);
    require(answer.cookie == ot3::network::CookieChange::Set);
    login_done.count_if(true);
    return in_small_letters({answer.session.data(), answer.session.size()});
}

/// `session`: of the last one who signed in, as in the cookie.
void send_request(FuzzedDataProvider& input, ot3::network::WebRequests& web, TestUnit& unit, std::uint32_t now_s,
                  std::string& session) {
    const auto [path, good_body] = input.PickValueInArray(kKnown);
    const std::string accept = input.ConsumeRandomLengthString(kLongestText);
    const std::string authorization = some_text(input, "Bearer secret", kLongestText);
    const std::string type = input.ConsumeBool() ? "application/json" : input.ConsumeRandomLengthString(kLongestText);
    const std::string cookie = some_text(input, "otsess=" + session, kLongestText);
    const std::string body = some_text(input, good_body, kLongestText);
    const Request request{.method = input.ConsumeBool() ? Method::Get : Method::Post,
                          .path = path,
                          .accept = accept,
                          .authorization = authorization,
                          .content_type = type,
                          .cookie = cookie,
                          .body = body};
    const auto rule = ot3::network::login_rule(unit.values, {});
    web.take(rule);
    const std::uint32_t before = unit.values.revision();
    const bool is_long = input.ConsumeBool();
    const std::size_t length = is_long ? input.ConsumeIntegral<std::uint32_t>() : body.size();
    const auto refusal = web.refuse_early(request, length, now_s);
    require(refusal.has_value() || !ot3::network::WebRequests::reads_body(request) ||
            length <= ot3::network::kLongestBody);  // the server reads it into a buffer of this size
    // Nobody gets in without a session. The password is known for /api/set only if the input has set it itself.
    const bool has_session = !session.empty() && in_small_letters(cookie).find(session) != std::string::npos;
    require(refusal.has_value() || !rule.on || is_free(path) || path == std::string_view("/api/set") || has_session);
    require(unit.values.revision() == before);
    const Answer answer = refusal.has_value() ? *refusal : web.answer(request, now_s);
    check(answer);
    if (answer.cookie == ot3::network::CookieChange::Set) {
        session = in_small_letters({answer.session.data(), answer.session.size()});
    }
    if (answer.cookie == ot3::network::CookieChange::Clear && has_session) {
        session.clear();
    }
    signed_in_request.count_if(!refusal.has_value() && rule.on && has_session && !is_free(path));
    setting_changed.count_if(unit.values.revision() != before);
    login_done.count_if(rule.on && answer.cookie == ot3::network::CookieChange::Set);
}

/// The program with nothing changed yet.
struct Fresh {
    TestUnit unit{ot3::Deviations{}};
    TestCrypto crypto;
    std::vector<char> buffer = std::vector<char>(24'576);
    ot3::network::Readings readings;
    ot3::network::WebRequests web{unit, crypto, buffer, readings};
};

/// Every good text is taken as it stands. A wrong one would leave its request untried without a sign of it.
void check_good_texts() {
    for (const auto& [path, good_body] : kKnown) {
        if (std::string_view(good_body).empty() || path == std::string_view("/login")) {  // sign_in() shows that one
            continue;
        }
        Fresh fresh;
        fresh.unit.choose_pushed_sources();
        Request request;
        request.method = Method::Post;
        request.path = path;
        request.content_type = "application/json";
        request.body = good_body;
        const auto refusal = fresh.web.refuse_early(request, request.body.size(), 0);
        const Answer answer = refusal.has_value() ? *refusal : fresh.web.answer(request, 0);
        if (answer.status != 200) {
            static_cast<void>(std::fprintf(stderr, "not taken: %s %s: %.*s\n", path, good_body,
                                           static_cast<int>(answer.text.size()), answer.text.data()));
        }
        require(answer.status == 200);
    }
    for (const char* message : kGoodMessages) {
        Fresh fresh;
        const std::uint32_t before = fresh.unit.values.revision();
        fresh.web.take_message(message);
        if (fresh.unit.values.revision() == before) {
            static_cast<void>(std::fprintf(stderr, "changes nothing: %s\n", message));
        }
        require(fresh.unit.values.revision() != before);
    }
}

}  // namespace

extern "C" int LLVMFuzzerInitialize(int* /*count*/, char*** /*arguments*/) {
    check_good_texts();
    return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    constexpr std::size_t kMostSteps = 40;
    FuzzedDataProvider input(data, size);
    TestUnit unit{ot3::Deviations{}};
    TestCrypto crypto;
    // The answer "busy" takes kStateTextBytes of it without asking; the server has 24,576 (web_memory.h).
    std::vector<char> buffer(input.ConsumeIntegralInRange<std::size_t>(ot3::update::kStateTextBytes, 24'576));
    ot3::network::Readings readings;
    ot3::network::WebRequests web(unit, crypto, buffer, readings);
    unit.choose_pushed_sources();
    std::uint32_t now_s = input.ConsumeIntegralInRange<std::uint32_t>(0, 1'000'000'000);
    std::string session = input.ConsumeBool() ? sign_in(web, unit, now_s) : std::string();
    for (std::size_t step = 0; step < kMostSteps && input.remaining_bytes() > 0; ++step) {
        now_s += input.ConsumeIntegral<std::uint16_t>();
        unit.is_busy = input.ConsumeBool();
        const std::string text = some_text(input, input.PickValueInArray(kGoodMessages), kLongestText);
        const std::uint32_t before = unit.values.revision();
        web.take_message(text);
        message_taken.count_if(unit.values.revision() != before);
        Request handshake;
        handshake.path = "/ws";
        handshake.cookie = text;
        static_cast<void>(web.admits_socket(handshake, now_s));
        static_cast<void>(ot3::network::read_credentials(text));
        send_request(input, web, unit, now_s, session);
        hold_wished.count_if(unit.hold_wanted.has_value());
    }
    return 0;
}
