#pragma once

#include <cmath>
#include <cstdint>
#include <optional>
#include <span>
#include <string>

#include "control_rig.h"
#include "ot3/fallback_limits.h"
#include "ot3/weather_client.h"
#include "ot3/weather_transfer.h"
#include "weather_bench.h"

/// A house heated by the curve, with its outside temperature from a weather service.
namespace ot3::weather::test {

using control::fallback::kHourMs;
using control::fallback::kMinuteMs;
using Origin = control::CurveOutside::Origin;

/// What the service does with a request.
struct Reply {
    std::optional<int> status;
    std::string body;
    std::uint32_t takes_ms = 1000;
};

inline Reply good(Service service, const char* temperature) {
    return {.status = 200, .body = good_body(service, temperature, "-20.0")};
}

/// A cold house heated by the curve: 54 degrees of flow at 0 outside, 1.2 less for each degree. The device half is
/// played by step(), with an answer in two pieces.
struct House : ot3::test::ControlRig {
    explicit House(OutsideSource source, const Deviations& deviations = {}, std::uint32_t start_ms = 5000)
        : ControlRig(deviations, start_ms), client(deviations) {
        enter(stored, source);
        builtin.temperature_c = 19.0;
        settings.heating.mode = control::HeatingMode::Heat;
        settings.heating.algorithm = control::Algorithm::Curve;
    }

    void step(std::uint32_t step_ms = 1000) {
        const std::uint32_t then_ms = now_ms + step_ms;
        settings.sensors.outside_source = static_cast<OutsideSource>(stored.get<Id::OutTempSrc>());
        settings.sensors.use_feels_like = stored.get<Id::UsePerceivTemp>();
        settings.sensors.weather_is_incomplete = !what_is_missing(stored).empty();
        if (runs && then_ms - asked_ms >= reply.takes_ms) {
            runs = false;
            const std::span<const char> body(reply.body);
            if (transfer.take(then_ms, body.first(body.size() / 2))) {
                (void)transfer.take(then_ms, body.subspan(body.size() / 2));
            }
            transfer.finish(then_ms, reply.status);
            client.take(then_ms, transfer.outcome(), sensors);
        }
        if (const std::optional<Request> request = client.next_request(then_ms, stored, online)) {
            REQUIRE_FALSE(runs);
            transfer.begin(then_ms, *request);
            runs = true;
            asked_ms = then_ms;
            ++requests_sent;
        }
        change_settings();
        pass(step_ms);
    }
    void steps_for(std::uint32_t duration_ms, std::uint32_t step_ms = 1000) {
        for (std::uint32_t done_ms = 0; done_ms < duration_ms; done_ms += step_ms) {
            step(step_ms);
        }
    }

    /// Heats with the flow temperature that belongs to this outside temperature.
    [[nodiscard]] bool heats_for(double outside_c, Origin origin) const {
        const control::CurveOutside& curve = sensors.orders().curve_outside;
        const double flow_c = 54.0 - (1.2 * outside_c);
        return requests().heating && curve.origin == origin &&
               std::fabs(static_cast<double>(curve.value_c) - outside_c) < 0.001 &&
               std::fabs(static_cast<double>(controller.flow_setpoint()) - flow_c) < 0.01;
    }
    [[nodiscard]] float outside_c() const { return sensors.orders().outside_c; }

    settings::Settings stored;
    Client client;
    Transfer transfer;
    Reply reply;
    bool online = true;
    bool runs = false;
    std::uint32_t asked_ms = 0;
    int requests_sent = 0;
};

struct Source {
    OutsideSource source;
    Service service;
};
inline constexpr Source kBoth[] = {{OutsideSource::WeatherApi, Service::WeatherApi},
                                   {OutsideSource::OpenWeatherMap, Service::OpenWeatherMap}};

}  // namespace ot3::weather::test
