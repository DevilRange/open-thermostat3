#include "web_requests.h"

#include <algorithm>

#include "cut.h"
#include "live_message.h"
#include "ot3/json_reader.h"
#include "ot3/number_text.h"
#include "ot3/settings_config.h"
#include "ot3/update/request_rules.h"
#include "ot3/update/state_text.h"
#include "page_files.h"
#include "wifi_part.h"

namespace ot3::network {

namespace {

using update::LockHolder;

constexpr std::string_view kLogin = "/login";
constexpr std::string_view kSetValues = "/api/set";
constexpr std::string_view kLogout = "/logout";
constexpr std::string_view kSaveConfig = "/save-config";

/// `application/json` in small or capital letters, with or without parameters.
bool is_json_type(std::string_view content_type) {
    constexpr std::string_view kJson = "application/json";
    const std::string_view type = control::without_blanks(front_of(content_type, content_type.find(';')));
    return std::ranges::equal(type, kJson, [](char sent, char expected) {
        const bool is_capital = sent >= 'A' && sent <= 'Z';
        return (is_capital ? static_cast<char>(sent - 'A' + 'a') : sent) == expected;
    });
}

}  // namespace

std::optional<Answer> WebRequests::refuse_early(const Request& headers, std::size_t body_length, std::uint32_t now_s) {
    const Route* const route = find_route(headers.method, headers.path);
    if (route == nullptr) {
        return Answer{.status = kNotFound, .text = "Not found"};
    }
    const bool bearer_allowed = route->access == Access::SignedInOrBearer;
    if (route->access != Access::Free && !sign_in_.admits(headers, bearer_allowed, now_s)) {
        return SignIn::refusal(headers);
    }
    if (route->needs_json_type && !is_json_type(headers.content_type)) {
        return Answer{.status = kUnsupportedMediaType, .text = "This endpoint requires Content-Type: application/json"};
    }
    return check_body_length(*route, body_length);
}

bool WebRequests::reads_body(const Request& headers) {
    return headers.method == Method::Post && headers.path != kLogout;
}

std::optional<Answer> WebRequests::refuse_unsigned(const Request& request, std::uint32_t now_s) {
    if (is_free_page(request.path) || sign_in_.admits(request, false, now_s)) {
        return std::nullopt;
    }
    return SignIn::refusal(request);
}

Answer WebRequests::answer(const Request& request, std::uint32_t now_s) {
    const Route* const route = find_route(request.method, request.path);
    if (route == nullptr) {
        return {.status = kNotFound, .text = "Not found"};
    }
    if (route->handler == nullptr) {
        return route->path == kLogin ? sign_in_.log_in(request, now_s) : sign_in_.log_out(request);
    }
    new_password_ =
        route->path == kSaveConfig ? hash_new_password(crypto_, request.body, fixes_.settings) : std::nullopt;
    return route->lock == LockHolder::Nobody ? answer_in_main_loop(*route, request) : answer_with_lock(*route, request);
}

/// After a reset the unit restarts. Until then nothing else may begin, so the lock stays; the same reset once more is
/// harmless.
Answer WebRequests::answer_with_lock(const Route& route, const Request& request) {
    update::UpdateLock& lock = unit_.update_lock();
    const bool waits_for_restart = lock.holder() == LockHolder::Reset && route.lock == LockHolder::Reset;
    if (!waits_for_restart && !lock.try_take(route.lock)) {
        return {
            .status = static_cast<std::uint16_t>(update::kBusy.http_status),
            .type = ContentType::Json,
            .text =
                update::refusal_text(buffer_.first<update::kStateTextBytes>(), update::kBusy.code, update::kBusy.text),
        };
    }
    const Answer answer = answer_in_main_loop(route, request);
    if (!waits_for_restart && (route.lock != LockHolder::Reset || answer.status != kOk)) {
        lock.release(route.lock);
    }
    return answer;
}

bool WebRequests::admits_socket(const Request& headers, std::uint32_t now_s) {
    return sign_in_.admits(headers, false, now_s);
}

void WebRequests::take_message(std::string_view message) {
    static_cast<void>(unit_.in_main_loop([this, message](MainLoop& main) {
        read(main);
        if (const std::optional<float> room_setpoint = take_live_message(main.settings(), readings_, fixes_, message)) {
            main.set_room_setpoint(*room_setpoint);
        }
    }));
}

/// In the main loop.
void WebRequests::read(MainLoop& main) {
    using Health = RoomSensorReadings::Health;
    readings_ = {};
    main.read(readings_);
    const bool is_pushed = static_cast<control::RoomSource>(main.settings().get<settings::Id::TempSource>()) ==
                           control::RoomSource::Pushed;
    const bool was_refused = taken_before_refusal_ == main.sensors().pushed_room().taken();
    if (fixes_.refused_value_warns && is_pushed && was_refused && readings_.room_sensor.health == Health::Good) {
        readings_.room_sensor.health = Health::Warning;
    }
}

std::optional<Answer> WebRequests::check_body_length(const Route& route, std::size_t length) const {
    if (route.method == Method::Get || route.path == kLogout) {
        return std::nullopt;  // never read, see reads_body()
    }
    const bool is_login = route.path == kLogin;
    if (is_login && !sign_in_.is_on() && length <= kLongestBody) {
        return std::nullopt;  // there is nothing to look at
    }
    const std::size_t longest_login =
        fixes_.settings.password_length_checked ? kLongestLoginBody : kLongestLoginBodyOfOriginal;
    if (length != 0 && length <= (is_login ? longest_login : kLongestBody)) {
        return std::nullopt;
    }
    return Answer{.status = kBadRequest, .text = is_login ? "Invalid body" : "Invalid request body size"};
}

Answer WebRequests::answer_in_main_loop(const Route& route, const Request& request) {
    Answer answer;
    LoginRule rule;
    const std::string_view new_password =
        new_password_.has_value() ? std::string_view(new_password_->data(), new_password_->size()) : "";
    const bool done = unit_.in_main_loop([&](MainLoop& main) {
        read(main);
        const std::uint32_t taken = main.sensors().pushed_room().taken();
        readings_.storage_works = unit_.storage() == Storage::Works;
        if (wifi_ != nullptr) {
            wifi_->read(readings_.wifi);
        }
        answer = route.handler({
            .request = &request,
            .main = &main,
            .readings = &readings_,
            .buffer = buffer_,
            .fixes = &fixes_,
            .new_password = new_password,
        });
        rule = login_rule(main.settings(), fixes_);
        if (route.path == kSetValues && answer.status != kOk && main.sensors().pushed_room().taken() == taken) {
            taken_before_refusal_ = taken;
        }
    });
    if (!done) {
        return {.status = kUnavailable, .text = "The thermostat is busy, nothing was changed"};
    }
    sign_in_.take(rule);
    return answer;
}

}  // namespace ot3::network
