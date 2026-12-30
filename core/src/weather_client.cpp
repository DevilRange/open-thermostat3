#include "ot3/weather_client.h"

#include <utility>

#include "ot3/elapsed.h"

namespace ot3::weather {

namespace {

// Spec 05b, section 8.
constexpr std::uint32_t kSecondMs = 1000;
constexpr std::uint32_t kPeriodMs = 600 * kSecondMs;
constexpr std::uint32_t kRetryMs = 60 * kSecondMs;
constexpr std::uint32_t kEarlyRetryMs = 6 * kSecondMs;
constexpr std::uint32_t kEarlyMs = 300 * kSecondMs;

}  // namespace

std::optional<Request> Client::next_request(std::uint32_t now_ms, const settings::Settings& settings, bool is_online) {
    const bool has_changed = seen_revision_ != settings.revision();
    seen_revision_ = settings.revision();
    std::optional<Request> request = has_changed ? Request::from(settings, deviations_) : wanted_;
    if (request != wanted_) {
        want(request);
    }
    update(now_ms);
    if (!is_online || is_running_ || is_pausing_ || is_overlooked(now_ms)) {
        request.reset();
    }
    if (request.has_value()) {
        is_running_ = true;
        is_new_ = false;
    }
    return request;
}

void Client::take(std::uint32_t now_ms, const Outcome& outcome, control::SettingsPass& sensors) {
    const bool was_running = std::exchange(is_running_, false);
    const bool was_outdated = std::exchange(is_outdated_, false);
    if (!was_running || was_outdated || !wanted_.has_value()) {
        return;  // without a pause: what is wanted now is asked for at once
    }
    pause_began_ms_ = now_ms;
    is_pausing_ = true;
    has_failed_ = !outcome.temperatures.has_value();
    if (has_failed_) {
        return;
    }
    const bool is_weather_api = wanted_->service() == Service::WeatherApi;
    control::WeatherReport& report = is_weather_api ? sensors.weather_api() : sensors.open_weather_map();
    report.take(now_ms, outcome.temperatures->measured_c, outcome.temperatures->feels_like_c);
    (is_weather_api ? has_weather_api_answered_ : has_open_weather_map_answered_) = true;
}

/// Begins anew with this request. The answer to a running one is of no use any more.
void Client::want(const std::optional<Request>& request) {
    const bool only_key_is_new = request.has_value() && wanted_.has_value() && request->has_place_of(*wanted_);
    wanted_ = request;
    if (only_key_is_new && !deviations_.weather_needs_key_and_position) {
        return;  // the original tries it with the next regular request
    }
    is_new_ = true;
    is_outdated_ = is_running_;
    is_pausing_ = false;
}

/// Ends the spans that are over. In every pass, so that none of them comes back when the counter wraps.
void Client::update(std::uint32_t now_ms) {
    started_ms_ = started_ms_.value_or(now_ms);
    is_early_ = is_early_ && elapsed_ms(now_ms, *started_ms_) <= kEarlyMs;
    is_pausing_ = is_pausing_ && !has_elapsed(now_ms, pause_began_ms_, pause_ms());
}

/// The original takes "never asked" for the time 0, which lies ahead while the counter is in its upper half (B182).
bool Client::is_overlooked(std::uint32_t now_ms) const {
    constexpr std::uint32_t kUpperHalfMs = 1U << 31U;
    return is_new_ && now_ms >= kUpperHalfMs && !deviations_.weather_asked_at_any_uptime;
}

std::uint32_t Client::pause_ms() const {
    if (!has_failed_) {
        return kPeriodMs;
    }
    const bool is_weather_api = wanted_.has_value() && wanted_->service() == Service::WeatherApi;
    const bool has_answered = is_weather_api ? has_weather_api_answered_ : has_open_weather_map_answered_;
    return is_early_ && !has_answered ? kEarlyRetryMs : kRetryMs;
}

}  // namespace ot3::weather
