// Weather services: what an answer is worth, and how it is collected (spec 05b, section 8).
#include "ot3/weather_answer.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cstdint>
#include <set>
#include <span>
#include <string>

#include "ot3/weather_transfer.h"
#include "weather_bench.h"

namespace ot3::weather {
namespace {

using namespace test;

constexpr Service kServices[] = {Service::WeatherApi, Service::OpenWeatherMap};

bool is_value(const Outcome& outcome, float measured_c, float feels_like_c) {
    return outcome.temperatures.has_value() && outcome.temperatures->measured_c == measured_c &&
           outcome.temperatures->feels_like_c == feels_like_c;
}

TEST_CASE("weather answer: both temperatures of both services") {
    for (const Service service : kServices) {
        CHECK(is_value(read_answer(service, 200, good_body(service, "-3.5", "-8.25")), -3.5F, -8.25F));
        CHECK(is_value(read_answer(service, 200, good_body(service, "7", "0")), 7.0F, 0.0F));
        CHECK(is_value(read_answer(service, 200, good_body(service, "-50.0", "85.0")), -50.0F, 85.0F));
    }
}

TEST_CASE("weather answer: both have to be numbers from -50 to 85") {
    for (const Service service : kServices) {
        for (const char* odd : {"null", "\"7.0\"", "true", "[7.0]", "{}", "NaN", "\"nan\"", "Infinity", "1e999",
                                "-50.1", "85.1", "-273.15", "280.35", "7,5", "", "--7"}) {
            CAPTURE(odd);
            CHECK(is_failure(read_answer(service, 200, good_body(service, odd, "7.0")), Failure::Unreadable));
            CHECK(is_failure(read_answer(service, 200, good_body(service, "7.0", odd)), Failure::Unreadable));
        }
    }
}

TEST_CASE("weather answer: cut off anywhere it is no answer") {
    for (const Service service : kServices) {
        const std::string body = good_body(service, "7.0", "3.0");
        for (std::size_t size = 0; size < body.size(); ++size) {
            CHECK(is_failure(read_answer(service, 200, std::string_view(body).substr(0, size)), Failure::Unreadable));
        }
    }
}

TEST_CASE("weather answer: something else with status 200") {
    const std::string page = "<html><body>Please log in to the hotel network</body></html>";
    const std::string deep = std::string(3000, '[');
    for (const Service service : kServices) {
        for (const std::string& body :
             {page, deep, std::string("[]"), std::string("{}"), std::string("200"), std::string(4096, '\0'),
              std::string(R"({"current":7,"main":[1,2]})"), std::string(R"({"temp_c":7,"feelslike_c":7,"temp":7})")}) {
            CHECK(is_failure(read_answer(service, 200, body), Failure::Unreadable));
        }
    }
    CHECK(is_failure(read_answer(Service::WeatherApi, 200, good_body(Service::OpenWeatherMap, "7", "7")),
                     Failure::Unreadable));
}

TEST_CASE("weather answer: the status says why there is none") {
    const auto error = [](int code) {
        return R"({"error":{"code":)" + std::to_string(code) + R"(,"message":"made up"}})";
    };
    const auto weather_api = [&error](int status, int code) {
        return read_answer(Service::WeatherApi, status, error(code));
    };
    CHECK(is_failure(weather_api(401, 2006), Failure::WrongKey));
    CHECK(is_failure(weather_api(403, 2008), Failure::WrongKey));
    CHECK(is_failure(weather_api(403, 2009), Failure::WrongKey));
    CHECK(is_failure(weather_api(403, 2007), Failure::QuotaUsedUp));
    CHECK(is_failure(weather_api(403, 2011), Failure::QuotaUsedUp));
    CHECK(is_failure(weather_api(429, 2012), Failure::QuotaUsedUp));
    CHECK(is_failure(weather_api(400, 1006), Failure::Refused));
    for (const Service service : kServices) {
        const std::string good = good_body(service, "7.0", "7.0");  // even with a good body
        for (const int status : {301, 302, 303, 307, 308, 399}) {
            CHECK(is_failure(read_answer(service, status, good), Failure::Redirected));
        }
        for (const int status : {-1, 0, 100, 201, 204, 299, 400, 404, 500, 503, 100'000}) {
            CHECK(is_failure(read_answer(service, status, good), Failure::Refused));
        }
        CHECK(is_failure(read_answer(service, 401, ""), Failure::WrongKey));
        CHECK(is_failure(read_answer(service, 403, "not JSON"), Failure::WrongKey));
        CHECK(is_failure(read_answer(service, 429, good), Failure::QuotaUsedUp));
    }
}

TEST_CASE("weather answer: every failure has its own text for the log") {
    std::set<std::string_view> texts;
    for (int failure = 0; failure <= static_cast<int>(Failure::Unreadable); ++failure) {
        texts.insert(text_of(static_cast<Failure>(failure)));
    }
    CHECK(texts.size() == 8);
}

/// A transfer that has begun at 1000.
Transfer& begun(Transfer& transfer, Service service = Service::WeatherApi) {
    settings::Settings settings;
    enter(settings, service == Service::WeatherApi ? OutsideSource::WeatherApi : OutsideSource::OpenWeatherMap);
    transfer.begin(1000, Request::from(settings, {}).value());
    return transfer;
}

TEST_CASE("weather transfer: the answer may come in pieces of any size") {
    for (const Service service : kServices) {
        const std::string body = good_body(service, "7.0", "3.0");
        for (std::size_t size = 1; size <= body.size(); ++size) {
            Transfer transfer;
            begun(transfer, service);
            CHECK(transfer.request().service() == service);
            for (std::size_t start = 0; start < body.size(); start += size) {
                REQUIRE(transfer.take(1500, std::span(body).subspan(start, std::min(size, body.size() - start))));
            }
            CHECK(transfer.take(1500, {}));
            transfer.finish(2000, 200);
            REQUIRE(is_value(transfer.outcome(), 7.0F, 3.0F));
        }
    }
}

TEST_CASE("weather transfer: too much is refused, exactly the limit is not") {
    const std::string body = good_body(Service::WeatherApi, "7.0", "3.0");
    std::string largest = body + std::string(Transfer::kLargestAnswer - body.size(), ' ');
    Transfer transfer;
    CHECK(begun(transfer).take(1500, largest));
    transfer.finish(1500, 200);
    CHECK(is_value(transfer.outcome(), 7.0F, 3.0F));

    CHECK(begun(transfer).take(1500, largest));
    CHECK_FALSE(transfer.take(1500, std::string_view(" ")));
    CHECK_FALSE(transfer.take(1500, {}));
    transfer.finish(1500, 200);
    CHECK(is_failure(transfer.outcome(), Failure::TooLarge));

    largest += ' ';
    CHECK_FALSE(begun(transfer).take(1500, largest));
    transfer.finish(1500, std::nullopt);
    CHECK(is_failure(transfer.outcome(), Failure::TooLarge));

    CHECK(begun(transfer).take(1500, body));  // nothing is left of the one before
    transfer.finish(1500, 200);
    CHECK(is_value(transfer.outcome(), 7.0F, 3.0F));
}

TEST_CASE("weather transfer: an answer without an end stops by itself") {
    for (const std::uint32_t step_ms : {0U, 1000U}) {  // as fast as possible; a byte a second
        Transfer transfer;
        begun(transfer);
        std::uint32_t now_ms = 1000;
        int pieces = 0;
        while (transfer.take(now_ms, std::string_view("{"))) {
            now_ms += step_ms;
            ++pieces;
        }
        CHECK(pieces == (step_ms == 0 ? 4096 : 20));
        transfer.finish(now_ms, 200);
        CHECK(is_failure(transfer.outcome(), step_ms == 0 ? Failure::TooLarge : Failure::TooSlow));
    }
}

TEST_CASE("weather transfer: late, broken and silent") {
    const std::string body = good_body(Service::WeatherApi, "7.0", "3.0");
    Transfer transfer;
    CHECK(is_failure(transfer.outcome(), Failure::NotReached));
    begun(transfer).finish(20'999, std::nullopt);
    CHECK(is_failure(transfer.outcome(), Failure::NotReached));
    begun(transfer).finish(21'000, std::nullopt);
    CHECK(is_failure(transfer.outcome(), Failure::TooSlow));
    CHECK(begun(transfer).take(20'999, body));
    transfer.finish(60'000, 200);  // all of it came in time
    CHECK(is_value(transfer.outcome(), 7.0F, 3.0F));
    CHECK_FALSE(begun(transfer).take(21'000, body));
    transfer.finish(21'000, 200);
    CHECK(is_failure(transfer.outcome(), Failure::TooSlow));
    CHECK(begun(transfer).take(2000, body));
    transfer.finish(2000, std::nullopt);  // broken off, although it looks complete
    CHECK(is_failure(transfer.outcome(), Failure::NotReached));
    begun(transfer).finish(90'000, 401);
    CHECK(is_failure(transfer.outcome(), Failure::WrongKey));
    begun(transfer).finish(90'000, 200);
    CHECK(is_failure(transfer.outcome(), Failure::Unreadable));
}

TEST_CASE("weather transfer: across the wrap of the counter") {
    settings::Settings settings;
    enter(settings, OutsideSource::OpenWeatherMap);
    Transfer transfer;
    const std::uint32_t start_ms = std::uint32_t{0} - 5000;
    transfer.begin(start_ms, Request::from(settings, {}).value());
    CHECK(transfer.take(14'999, std::string_view("{")));
    CHECK_FALSE(transfer.take(15'000, std::string_view("}")));
}

}  // namespace
}  // namespace ot3::weather
