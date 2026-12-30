#include "ot3/weather_answer.h"

#include "ot3/json_reader.h"
#include "ot3/sensor_rules.h"

namespace ot3::weather {

namespace {

constexpr JsonReading kReading = JsonReading::AsTheOriginal;

struct Names {
    std::string_view object;
    std::string_view measured;
    std::string_view feels_like;
};

constexpr Names names_of(Service service) {
    return service == Service::WeatherApi ? Names{"current", "temp_c", "feelslike_c"}
                                          : Names{"main", "temp", "feels_like"};
}

// Functions marked noinline keep their stack frames apart, so that they do not add up in one.

/// The member of an object that is itself a member of the answer.
JsonValue inner_member(std::string_view body, std::string_view object, std::string_view name) {
    const JsonValue outer = find_member({.text = body, .reading = kReading}, object);
    return find_member({.text = outer.raw, .reading = kReading}, name);
}

[[gnu::noinline]] std::optional<float> temperature(std::string_view body, std::string_view object,
                                                   std::string_view name) {
    const std::optional<float> number = number_of(inner_member(body, object, name));
    return number.has_value() && control::contains(control::kWeatherRange, *number) ? number : std::nullopt;
}

[[gnu::noinline]] Outcome read_temperatures(Service service, std::string_view body) {
    const Names names = names_of(service);
    const std::optional<float> measured_c = temperature(body, names.object, names.measured);
    const std::optional<float> feels_like_c = temperature(body, names.object, names.feels_like);
    if (!is_json(body, kReading) || !measured_c.has_value() || !feels_like_c.has_value()) {
        return {.temperatures = std::nullopt, .failure = Failure::Unreadable};
    }
    return {.temperatures = Temperatures{.measured_c = *measured_c, .feels_like_c = *feels_like_c}};
}

/// WeatherAPI says 403 both for a key without the right to the answer and for a quota that is used up. Its numbers:
/// https://www.weatherapi.com/docs/error-codes/, looked up on 2026-12-30.
Failure forbidden(std::string_view body) {
    constexpr std::int64_t kMonthlyQuota = 2007;
    constexpr std::int64_t kOwnLimitOfKey = 2011;
    const std::optional<std::int64_t> code = whole_of(inner_member(body, "error", "code"));
    return code == kMonthlyQuota || code == kOwnLimitOfKey ? Failure::QuotaUsedUp : Failure::WrongKey;
}

Failure failure_of(int status, std::string_view body) {
    constexpr int kFirstRedirect = 300;
    constexpr int kFirstError = 400;
    constexpr int kUnauthorized = 401;
    constexpr int kForbidden = 403;
    constexpr int kTooManyRequests = 429;
    if (status == kUnauthorized) {
        return Failure::WrongKey;
    }
    if (status == kForbidden) {
        return forbidden(body);
    }
    if (status == kTooManyRequests) {
        return Failure::QuotaUsedUp;
    }
    return status >= kFirstRedirect && status < kFirstError ? Failure::Redirected : Failure::Refused;
}

}  // namespace

std::string_view text_of(Failure failure) {
    switch (failure) {
        case Failure::NotReached:
            return "not reached";
        case Failure::TooSlow:
            return "too slow";
        case Failure::TooLarge:
            return "answer too large";
        case Failure::Redirected:
            return "sent to another address, not followed";
        case Failure::WrongKey:
            return "key refused";
        case Failure::QuotaUsedUp:
            return "more requests than the key allows";
        case Failure::Refused:
            return "request refused";
        case Failure::Unreadable:
            break;
    }
    return "answer without usable temperatures";
}

Outcome read_answer(Service service, int status, std::string_view body) {
    constexpr int kOk = 200;
    return status == kOk ? read_temperatures(service, body)
                         : Outcome{.temperatures = std::nullopt, .failure = failure_of(status, body)};
}

}  // namespace ot3::weather
