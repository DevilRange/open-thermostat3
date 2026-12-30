// Weather services: any answer in pieces of any size at any time, and any key and position.
#include <fuzzer/FuzzedDataProvider.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "accepted.h"
#include "fuzz_check.h"
#include "fuzz_settings.h"
#include "ot3/settings.h"
#include "ot3/weather_answer.h"
#include "ot3/weather_request.h"
#include "ot3/weather_transfer.h"

namespace {

using namespace ot3::weather;
using ot3::settings::Id;
using ot3::settings::Settings;
using ot3::test::Accepted;
using ot3::test::require;

Accepted request_built("request built");
Accepted temperatures_read("answer with temperatures read");

/// Only characters that may stand in an address, and nothing but the one key in it.
void check_url(std::string_view url) {
    constexpr std::string_view kAllowed = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-._~:/?&=,%";
    require(url.size() < Request::kLongestUrl);
    require(url.find_first_not_of(kAllowed) == std::string_view::npos);
    require(url.starts_with("http://api."));
}

std::optional<Request> some_request(FuzzedDataProvider& input, Settings& settings) {
    settings.set<Id::OutTempSrc>(input.ConsumeIntegralInRange<std::uint8_t>(3, 6));
    settings.set<Id::LocationLat>(ot3::test::any_float(input));
    settings.set<Id::LocationLng>(ot3::test::any_float(input));
    require(settings.set(Id::WeatherApi, input.ConsumeRandomLengthString(300)));
    require(settings.set(Id::OpenWeatherApi, input.ConsumeRandomLengthString(300)));
    ot3::Deviations deviations;
    deviations.weather_needs_key_and_position = input.ConsumeBool();
    return Request::from(settings, deviations);
}

/// Any bytes, or something that brings the text nearer to a good answer.
std::string some_piece(FuzzedDataProvider& input) {
    if (input.ConsumeBool()) {
        return input.ConsumeRandomLengthString();
    }
    return input.PickValueInArray(
        {R"({"current":{"temp_c":-3.5,"feelslike_c":-8.25}})", R"({"main":{"temp":7,"feels_like":0.5}})",
         R"({"current":{"temp_c":)", R"(,"feelslike_c":)", R"({"main":{"temp":)", R"(,"feels_like":)",
         R"({"error":{"code":)", "2007", "-7.5", "85.1", "null", "\"7\"", "}}", "}", ",", "[1,{}]"});
}

void check_outcome(const Outcome& outcome, int status) {
    if (!outcome.temperatures.has_value()) {
        require(!text_of(outcome.failure).empty());
        return;
    }
    require(status == 200);
    temperatures_read.count_if(true);
    for (const float value_c : {outcome.temperatures->measured_c, outcome.temperatures->feels_like_c}) {
        require(value_c >= -50.0F && value_c <= 85.0F);
    }
}

bool are_same(const Outcome& one, const Outcome& other) {
    if (one.temperatures.has_value() != other.temperatures.has_value()) {
        return false;
    }
    return one.temperatures.has_value() ? one.temperatures->measured_c == other.temperatures->measured_c &&
                                              one.temperatures->feels_like_c == other.temperatures->feels_like_c
                                        : one.failure == other.failure;
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    FuzzedDataProvider input(data, size);
    const auto settings = std::make_unique<Settings>();
    const std::optional<Request> request = some_request(input, *settings);
    if (request.has_value()) {
        check_url(request->secret_url());
        request_built.count_if(true);
    }

    const auto transfer = std::make_unique<Transfer>();
    std::uint32_t now_ms = input.ConsumeIntegral<std::uint32_t>();
    transfer->begin(now_ms, request.value_or(Request()));
    const int status = input.ConsumeBool() ? 200 : input.ConsumeIntegral<int>();
    const bool is_quick = input.ConsumeBool();
    std::string body;
    bool goes_on = true;
    while (goes_on && input.remaining_bytes() > 0) {
        const std::string piece = some_piece(input);
        now_ms += is_quick ? 0 : input.ConsumeIntegralInRange<std::uint32_t>(0, 15'000);
        goes_on = transfer->take(now_ms, piece);
        if (goes_on) {
            body += piece;
        }
    }
    require(body.size() <= Transfer::kLargestAnswer);
    transfer->finish(now_ms, status);
    check_outcome(transfer->outcome(), status);
    if (goes_on) {
        require(are_same(transfer->outcome(), read_answer(transfer->request().service(), status, body)));
    }
    return 0;
}
