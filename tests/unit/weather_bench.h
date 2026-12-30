#pragma once

#include <doctest/doctest.h>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "ot3/control_settings.h"
#include "ot3/settings.h"
#include "ot3/weather_answer.h"
#include "ot3/weather_transfer.h"

/// What the tests of the weather services share. Every answer here is made up; nobody was asked.
namespace ot3::weather::test {

using control::OutsideSource;
using settings::Id;

inline constexpr std::string_view kKeyA = "0a1b2c3d4e5f60718293a4b5c6d7e8f";
inline constexpr std::string_view kKeyB = "00112233445566778899aabbccddeeff";

inline void choose(settings::Settings& settings, OutsideSource source) {
    settings.set<Id::OutTempSrc>(static_cast<std::uint8_t>(source));
}

/// A place and a key for each service.
inline void enter(settings::Settings& settings, OutsideSource source) {
    choose(settings, source);
    settings.set<Id::LocationLat>(47.5F);
    settings.set<Id::LocationLng>(-19.25F);
    CHECK(settings.set(Id::WeatherApi, kKeyA));
    CHECK(settings.set(Id::OpenWeatherApi, kKeyB));
}

/// An answer in the form of the service, with more fields than we need.
inline std::string good_body(Service service, const std::string& measured, const std::string& feels_like) {
    if (service == Service::WeatherApi) {
        return R"({"location":{"name":"Nowhere","lat":47.5,"lon":-19.25,"localtime":"2026-12-30 08:42"},)"
               R"("current":{"last_updated":"2026-12-30 08:30","temp_c":)" +
               measured + R"(,"temp_f":32.0,"condition":{"text":"Mist","code":1030},"feelslike_c":)" + feels_like +
               R"(,"uv":0.1}})";
    }
    return R"({"coord":{"lon":-19.25,"lat":47.5},"weather":[{"id":701,"main":"Mist"}],"main":{"temp":)" + measured +
           R"(,"feels_like":)" + feels_like + R"(,"temp_min":1.5,"humidity":93},"name":"Nowhere","cod":200})";
}

inline bool is_failure(const Outcome& outcome, Failure failure) {
    return !outcome.temperatures.has_value() && outcome.failure == failure;
}

}  // namespace ot3::weather::test
