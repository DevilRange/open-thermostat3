// Weather services: the address that is asked (spec 05b, section 8).
#include "ot3/weather_request.h"

#include <doctest/doctest.h>

#include <cstring>
#include <limits>
#include <string>

#include "original_behaviour.h"
#include "weather_bench.h"

namespace ot3::weather {
namespace {

using namespace test;
using ot3::test::as_the_original;

std::string url_of(const settings::Settings& settings, const Deviations& deviations = {}) {
    const std::optional<Request> request = Request::from(settings, deviations);
    return request.has_value() ? request->secret_url() : "none";
}

TEST_CASE("weather request: host, path and query of both services") {
    settings::Settings settings;
    enter(settings, OutsideSource::WeatherApi);
    CHECK(url_of(settings) ==
          "http://api.weatherapi.com/v1/current.json?key=0a1b2c3d4e5f60718293a4b5c6d7e8f"
          "&q=47.500000,-19.250000&aqi=no");
    choose(settings, OutsideSource::OpenWeatherMap);
    CHECK(url_of(settings) ==
          "http://api.openweathermap.org/data/2.5/weather?lat=47.500000&lon=-19.250000"
          "&units=metric&appid=00112233445566778899aabbccddeeff");
    CHECK(Request::from(settings, {})->service() == Service::OpenWeatherMap);
    CHECK(host_of(Service::WeatherApi) == "api.weatherapi.com");
    CHECK(host_of(Service::OpenWeatherMap) == "api.openweathermap.org");
}

TEST_CASE("weather request: none for any other source, also not for the vendor's service") {
    settings::Settings settings;
    enter(settings, OutsideSource::WeatherApi);
    for (int source = 0; source < 256; ++source) {
        settings.set<Id::OutTempSrc>(static_cast<std::uint8_t>(source));
        CHECK(Request::from(settings, {}).has_value() == (source == 4 || source == 5));
    }
}

TEST_CASE("weather request: none without a key or a position") {
    for (const OutsideSource source : {OutsideSource::WeatherApi, OutsideSource::OpenWeatherMap}) {
        settings::Settings settings;
        choose(settings, source);
        CHECK(url_of(settings) == "none");
        enter(settings, source);
        CHECK(settings.set(source == OutsideSource::WeatherApi ? Id::WeatherApi : Id::OpenWeatherApi, ""));
        CHECK(url_of(settings) == "none");  // the key of the other service does not help
        enter(settings, source);
        settings.set<Id::LocationLat>(0.0F);
        CHECK(url_of(settings).find("-19.250000") != std::string::npos);  // on the equator
        settings.set<Id::LocationLng>(0.0F);
        CHECK(url_of(settings) == "none");
        settings.set<Id::LocationLat>(51.4779F);
        CHECK(url_of(settings).find("51.477901") != std::string::npos);  // Greenwich
        for (const float odd :
             {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), 1e7F}) {
            settings.set<Id::LocationLng>(odd);
            CHECK(url_of(settings) == "none");
        }
    }
}

TEST_CASE("weather request: what is missing (B181)") {
    for (const OutsideSource source : {OutsideSource::WeatherApi, OutsideSource::OpenWeatherMap}) {
        const Id key = source == OutsideSource::WeatherApi ? Id::WeatherApi : Id::OpenWeatherApi;
        settings::Settings settings;
        choose(settings, source);
        CHECK(what_is_missing(settings) == "key and position");
        settings.set<Id::LocationLng>(-19.25F);
        CHECK(what_is_missing(settings) == "key");
        CHECK(settings.set(key, "k"));
        CHECK(what_is_missing(settings).empty());
        settings.set<Id::LocationLng>(-0.0F);
        CHECK(what_is_missing(settings) == "position");
        settings.set<Id::LocationLat>(47.5F);
        CHECK(what_is_missing(settings).empty());
        settings.set<Id::LocationLng>(std::numeric_limits<float>::quiet_NaN());
        CHECK(what_is_missing(settings) == "usable key or position");
        settings.set<Id::LocationLng>(6.5F);
        CHECK(settings.set(key, std::string(300, 'k')));
        CHECK(what_is_missing(settings) == "usable key or position");
        choose(settings, OutsideSource::Boiler);
        settings.set<Id::LocationLat>(0.0F);
        CHECK(what_is_missing(settings).empty());
    }
}

TEST_CASE("weather request: as the original, also without a key or a position") {
    settings::Settings settings;
    choose(settings, OutsideSource::WeatherApi);
    CHECK(url_of(settings, as_the_original()) ==
          "http://api.weatherapi.com/v1/current.json?key=&q=0.000000,0.000000&aqi=no");
    choose(settings, OutsideSource::OpenWeatherMap);
    CHECK(url_of(settings, as_the_original()) ==
          "http://api.openweathermap.org/data/2.5/weather?lat=0.000000&lon=0.000000&units=metric&appid=");
    CHECK(settings.set(Id::OpenWeatherApi, "KEY123"));
    settings.set<Id::LocationLat>(47.5F);
    settings.set<Id::LocationLng>(-19.25F);
    CHECK(url_of(settings, as_the_original()) == url_of(settings));
    choose(settings, OutsideSource::Boiler);
    CHECK(url_of(settings, as_the_original()) == "none");
}

TEST_CASE("weather request: a place that does not exist is asked for, the service refuses it (decision 48)") {
    settings::Settings settings;
    enter(settings, OutsideSource::WeatherApi);
    settings.set<Id::LocationLat>(2610.0F);
    settings.set<Id::LocationLng>(-999999.0F);
    CHECK(url_of(settings).find("&q=2610.000000,-999999.000000&") != std::string::npos);
}

TEST_CASE("weather request: every other character of the key is encoded") {
    settings::Settings settings;
    enter(settings, OutsideSource::OpenWeatherMap);
    CHECK(settings.set(Id::OpenWeatherApi, "aZ09-._~ &=?#%+/\r\n\"\x7F\xC3\xA4"));
    const std::string url = url_of(settings);
    CHECK(url.substr(url.find("&appid=")) == "&appid=aZ09-._~%20%26%3D%3F%23%25%2B%2F%0D%0A%22%7F%C3%A4");
}

TEST_CASE("weather request: a key that does not fit gives no request, never a cut one") {
    settings::Settings settings;
    enter(settings, OutsideSource::OpenWeatherMap);
    CHECK(settings.set(Id::OpenWeatherApi, "k"));
    const std::size_t room = Request::kLongestUrl - 1 - (url_of(settings).size() - 1);
    CHECK(room > 3 * kKeyB.size());
    CHECK(settings.set(Id::OpenWeatherApi, std::string(room, 'k')));
    CHECK(url_of(settings).size() == Request::kLongestUrl - 1);
    CHECK(settings.set(Id::OpenWeatherApi, std::string(room + 1, 'k')));
    CHECK(url_of(settings) == "none");
    CHECK(settings.set(Id::OpenWeatherApi, std::string(3999, ' ')));
    CHECK(url_of(settings) == "none");
    enter(settings, OutsideSource::WeatherApi);
    for (const std::size_t size : {std::size_t{150}, std::size_t{180}, std::size_t{200}, std::size_t{3999}}) {
        CHECK(settings.set(Id::WeatherApi, std::string(size, 'k')));
        const std::string url = url_of(settings);
        CHECK((url == "none" || url.ends_with(",-19.250000&aqi=no")));
    }
}

TEST_CASE("weather request: the longest position leaves room for a key of 32 characters that all need encoding") {
    settings::Settings settings;
    for (const OutsideSource source : {OutsideSource::WeatherApi, OutsideSource::OpenWeatherMap}) {
        enter(settings, source);
        settings.set<Id::LocationLat>(-999999.0F);
        settings.set<Id::LocationLng>(-999999.0F);
        const std::string key(32, '%');
        CHECK(settings.set(source == OutsideSource::WeatherApi ? Id::WeatherApi : Id::OpenWeatherApi, key));
        CHECK(url_of(settings) != "none");
    }
}

TEST_CASE("weather request: an empty one has an empty address") {
    CHECK(std::strlen(Request().secret_url()) == 0);
}

}  // namespace
}  // namespace ot3::weather
