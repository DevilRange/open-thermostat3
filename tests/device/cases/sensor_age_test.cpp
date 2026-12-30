// How old the value of each sensor is and what the outside sources say: from the sensors through the application to
// the answers of the page (spec 03c, 4.3; B94).
#include <doctest/doctest.h>

#include <cstdint>
#include <string>
#include <string_view>

#include "cases/boiler_bench.h"
#include "cases/page_bench.h"
#include "ot3/board/time.h"
#include "settings_mapping.h"
#include "state_answers.h"

namespace {

using ot3::control::OutsideSource;
using ot3::control::RoomSource;
using ot3::device_test::BoilerBench;
using ot3::device_test::PageBench;
using ot3::settings::Id;

constexpr std::uint32_t kPassMs = 1000;
constexpr std::uint32_t kKernelMs = 3'600'000;

/// The built-in sensor measures the same all the time, or cannot be reached.
class SensorPort final : public ot3::control::BuiltinSensorPort {
public:
    bool initialise() override { return works; }
    bool start_measurement() override { return works; }
    ot3::control::RawMeasurement read_measurement() override {
        using Status = ot3::control::RawMeasurement::Status;
        constexpr std::uint32_t k21C = 372'245;  // of 2^20 for 200 K, from -50
        return {.status = works ? Status::Done : Status::Failed, .temperature_raw = k21C, .humidity_raw = 0};
    }
    bool works = true;
};

class Unit {
public:
    explicit Unit(BoilerBench& bench) : page_(bench.part) {}

    template <Id kId>
    void choose(auto source) {
        page_.values.set<kId>(static_cast<std::uint8_t>(source));
        go_on(1);
    }
    void go_on(int seconds) {
        for (int second = 0; second < seconds; ++second) {
            ot3::board::wait_ms(kPassMs);
            const auto settings = ot3::app::control_settings(page_.values);
            static_cast<void>(sensors().run(ot3::board::now_ms(), settings, true, {}, port));
        }
    }
    ot3::control::SettingsPass& sensors() { return page_.sensors(); }
    bool status_has(std::string_view field) {
        CAPTURE(field);
        return has(page_.page(ot3::network::write_system_status), field);
    }
    bool outside_has(std::string_view field) { return has(page_.page(ot3::network::write_thermostat_state), field); }

    SensorPort port;

private:
    static bool has(const std::string& answer, std::string_view field) {
        INFO(answer);
        const bool is_there = answer.find(field) != std::string::npos;
        CHECK_MESSAGE(is_there, field);
        return is_there;
    }

    PageBench page_;
};

}  // namespace

TEST_CASE("the page shows how old the value of the chosen room sensor is") {
    BoilerBench::run(
        {},
        [](BoilerBench& bench) {
            Unit unit(bench);
            unit.choose<Id::TempSource>(RoomSource::External);
            unit.status_has(R"("sensorLastSeen":0,)");  // there was none (B94)
            unit.sensors().external().report(ot3::board::now_ms(), 20.5F);
            unit.go_on(40);
            unit.status_has(R"("sensorLastSeen":40,)");

            unit.choose<Id::TempSource>(RoomSource::Pushed);
            unit.status_has(R"("sensorLastSeen":0,)");
            static_cast<void>(unit.sensors().pushed_room().push(ot3::board::now_ms(), 19.0F));
            unit.go_on(75);
            unit.status_has(R"("sensorLastSeen":75,)");
            static_cast<void>(unit.sensors().pushed_room().push(ot3::board::now_ms(), 19.0F));
            unit.go_on(2);
            unit.status_has(R"("sensorLastSeen":2,)");  // the same value is a sign of life

            unit.choose<Id::TempSource>(RoomSource::Builtin);
            unit.go_on(60);
            unit.port.works = false;
            unit.go_on(300);
            CHECK(unit.sensors().builtin().age_ms(ot3::board::now_ms()).value_or(0) >= 290'000);
            const std::uint32_t age_s = *unit.sensors().builtin().age_ms(ot3::board::now_ms()) / 1000;
            unit.status_has("\"sensorLastSeen\":" + std::to_string(age_s) + ",");
        },
        kKernelMs);
}

TEST_CASE("the page shows value, state and age of every outside source") {
    BoilerBench::run(
        {},
        [](BoilerBench& bench) {
            Unit unit(bench);
            unit.choose<Id::OutTempSrc>(OutsideSource::WeatherApi);
            unit.outside_has(R"("weatherapiEnabled":true,"weatherapiConnected":false,)");
            unit.outside_has(R"("weatherapiLastSeen":0,)");
            unit.sensors().weather_api().take(ot3::board::now_ms(), -3.5F, -8.0F);
            unit.go_on(100);
            unit.outside_has(R"("weatherapiConnected":true,"weatherapiTemp":-3.5,"weatherapiTempFeelsLike":-8)");
            unit.outside_has(R"("weatherapiLastSeen":100,)");
            unit.outside_has(R"("openWeatherMapEnabled":false,"openWeatherMapConnected":false,)");

            unit.choose<Id::OutTempSrc>(OutsideSource::Pushed);
            unit.outside_has(R"("weatherapiEnabled":false,)");
            unit.outside_has(R"("mqttOutConnected":false)");
            static_cast<void>(unit.sensors().pushed_outside().push(ot3::board::now_ms(), 7.25F));
            unit.go_on(30);
            unit.outside_has(R"("mqttOutTemp":7.25,"mqttOutLastSeen":30,"mqttOutConnected":true)");

            unit.sensors().external().report(ot3::board::now_ms(), 4.5F);
            unit.go_on(5);
            unit.outside_has(R"("onewireTemp":4.5,"onewireLastSeen":5,"onewireConnected":true,"onewireWarning":false)");
        },
        kKernelMs);
}
