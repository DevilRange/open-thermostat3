#include "ot3/weather_request.h"

#include <array>

#include "ot3/control_settings.h"
#include "ot3/number_text.h"

namespace ot3::weather {

namespace {

using settings::Id;

constexpr std::string_view kScheme = "http://";  // as the original, see decision 64
constexpr std::string_view kEnd("\0", 1);

std::optional<Service> chosen_service(const settings::Settings& settings) {
    switch (static_cast<control::OutsideSource>(settings.get<Id::OutTempSrc>())) {
        case control::OutsideSource::WeatherApi:
            return Service::WeatherApi;
        case control::OutsideSource::OpenWeatherMap:
            return Service::OpenWeatherMap;
        default:
            return std::nullopt;
    }
}

std::string_view key_of(Service service, const settings::Settings& settings) {
    return service == Service::WeatherApi ? settings.get<Id::WeatherApi>() : settings.get<Id::OpenWeatherApi>();
}

// Functions marked noinline keep their stack frames apart, so that they do not add up in one.

/// What the user has not entered for the chosen service.
[[gnu::noinline]] std::string_view missing_entries(const settings::Settings& settings) {
    const std::optional<Service> service = chosen_service(settings);
    if (!service.has_value()) {
        return {};
    }
    // Both still at their default. One 0 alone is a place on the equator or in Greenwich.
    const bool has_position = settings.get<Id::LocationLat>() != 0.0F || settings.get<Id::LocationLng>() != 0.0F;
    if (key_of(*service, settings).empty()) {
        return has_position ? "key" : "key and position";
    }
    return has_position ? "" : "position";
}

[[gnu::noinline]] bool can_be_asked(const settings::Settings& settings) {
    static constexpr Deviations kOurs = firmware_deviations();
    return Request::from(settings, kOurs).has_value();
}

/// May stand in a query as it is (RFC 3986, "unreserved").
bool is_plain(char character) {
    constexpr std::string_view kMarks = "-._~";
    const bool is_letter = (character >= 'a' && character <= 'z') || (character >= 'A' && character <= 'Z');
    const bool is_digit = character >= '0' && character <= '9';
    return is_letter || is_digit || kMarks.find(character) != std::string_view::npos;
}

}  // namespace

std::string_view host_of(Service service) {
    return service == Service::WeatherApi ? "api.weatherapi.com" : "api.openweathermap.org";
}

std::string_view what_is_missing(const settings::Settings& settings) {
    if (!chosen_service(settings).has_value() || can_be_asked(settings)) {
        return {};
    }
    const std::string_view entries = missing_entries(settings);
    return entries.empty() ? "usable key or position" : entries;
}

[[gnu::noinline]] std::optional<Request> Request::from(const settings::Settings& settings,
                                                       const Deviations& deviations) {
    std::optional<Request> request;
    const std::optional<Service> service = chosen_service(settings);
    const bool may_ask = missing_entries(settings).empty() || !deviations.weather_needs_key_and_position;
    if (service.has_value() && may_ask) {
        request.emplace().service_ = *service;
        if (!request->read(settings)) {
            request.reset();
        }
    }
    return request;
}

bool Request::read(const settings::Settings& settings) {
    latitude_ = settings.get<Id::LocationLat>();
    longitude_ = settings.get<Id::LocationLng>();
    const std::string_view key = key_of(service_, settings);
    const bool fits = service_ == Service::WeatherApi ? add_weather_api(key) : add_open_weather_map(key);
    return fits && append(kEnd);
}

[[gnu::noinline]] bool Request::add_weather_api(std::string_view key) {
    return add_start("/v1/current.json?key=") && add_key(key) && add_coordinate("&q=", latitude_) &&
           add_coordinate(",", longitude_) && append("&aqi=no");
}

[[gnu::noinline]] bool Request::add_open_weather_map(std::string_view key) {
    return add_start("/data/2.5/weather") && add_coordinate("?lat=", latitude_) &&
           add_coordinate("&lon=", longitude_) && append("&units=metric&appid=") && add_key(key);
}

bool Request::operator==(const Request& other) const {
    return url_.view() == other.url_.view();
}

bool Request::has_place_of(const Request& other) const {
    return service_ == other.service_ && latitude_ == other.latitude_ && longitude_ == other.longitude_;
}

bool Request::add_start(std::string_view path) {
    return append(kScheme) && append(host_of(service_)) && append(path);
}

/// With 6 decimals, as the original. A place that does not exist is left to the service (decision 48).
[[gnu::noinline]] bool Request::add_coordinate(std::string_view name, float degrees) {
    constexpr unsigned kDecimals = 6;
    control::NumberBuffer buffer{};
    const std::optional<std::string_view> text = control::write_fixed(degrees, kDecimals, buffer);
    return text.has_value() && append(name) && append(*text);
}

[[gnu::noinline]] bool Request::append(std::string_view text) {
    return url_.append(text);
}

bool Request::add_key(std::string_view key) {
    constexpr std::string_view kDigits = "0123456789ABCDEF";
    constexpr unsigned kDigitBits = 4;
    constexpr unsigned kDigitMask = 0xF;
    bool fits = true;
    for (const char character : key) {
        const auto byte = static_cast<unsigned char>(character);
        const std::array<char, 3> encoded = {'%', kDigits[byte >> kDigitBits], kDigits[byte & kDigitMask]};
        const std::string_view all(encoded.data(), encoded.size());
        fits = fits && append(is_plain(character) ? std::string_view(&character, 1) : all);
    }
    return fits;
}

}  // namespace ot3::weather
