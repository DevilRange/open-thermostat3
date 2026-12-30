// The error line when a thermometer falls silent, from the sensor to the page and to the screen: without the fallback
// "Sensor error", as in the original; while the built-in sensor stands in (F01) the room is known, so the page has
// nothing to tell here, and the screen says who measures.
#include <doctest/doctest.h>

#include <array>
#include <memory>
#include <string>
#include <string_view>

#include "cases/boiler_bench.h"
#include "cases/page_bench.h"
#include "ot3/settings_pass.h"
#include "screen_part.h"
#include "settings_mapping.h"
#include "state_answers.h"

namespace {

using ot3::control::RawMeasurement;
using ot3::control::RoomSource;
using ot3::device_test::BoilerBench;
using ot3::device_test::PageBench;
using ot3::settings::Id;

/// The sensor in the unit: always 20 degrees, or without an answer.
class PlayedSensor final : public ot3::control::BuiltinSensorPort {
public:
    explicit PlayedSensor(bool works) : works_(works) {}
    [[nodiscard]] bool initialise() override { return works_; }
    [[nodiscard]] bool start_measurement() override { return works_; }
    [[nodiscard]] RawMeasurement read_measurement() override {
        constexpr std::uint32_t kTwentyDegrees = 367'002;  // of the AHT20: 200 degrees from -50 on, 20 bits
        return {.status = RawMeasurement::Status::Done, .temperature_raw = kTwentyDegrees};
    }

private:
    bool works_;
};

/// The unit with a Bluetooth thermometer that is heard for half a minute. A case has to end within the first minute:
/// here nobody answers for the boiler, and after a minute the page tells that instead.
class House {
public:
    House(BoilerBench& bench, bool has_fallback, bool builtin_works)
        : bench_(bench), page_(std::make_unique<PageBench>(bench.part)), builtin_(builtin_works) {
        page_->values.set<Id::SensorFallback>(has_fallback);
        thermometer = {.ready = true, .good = true, .value_c = 21.0F};
        live(30);
    }

    void live(int seconds) {
        for (int second = 0; second < seconds; ++second) {
            ot3::control::ControlSettings settings = ot3::app::control_settings(page_->values);
            settings.sensors.room_source = RoomSource::Ble;
            input_.orders =
                page_->sensors().run(bench_.now_ms, settings, is_first_, {.ble = thermometer, .boiler = {}}, builtin_);
            is_first_ = false;
            bench_.part.tell(input_);
            bench_.work_until(bench_.now_ms + 1'000);
        }
    }

    [[nodiscard]] bool tells(std::string_view member) {
        const std::string status = page_->page(ot3::network::write_system_status);
        CAPTURE(status);
        return status.find(member) != std::string::npos;
    }

    /// The trouble that the status line of the screen tells, or nothing.
    [[nodiscard]] std::string error_on_screen() const {
        const ot3::OwnTroubleSigns& ours = ot3::kNoOwnTrouble;
        return std::string(
            ot3::app::screen_trouble(bench_.part.state(), input_.orders, {}, ours, bench_.now_ms).text());
    }

    /// The one for Bluetooth, if that is the chosen source.
    [[nodiscard]] bool symbol_is_lit() const {
        return ot3::app::screen_view(page_->values, input_.orders, {}).room_sensor.works;
    }

    ot3::control::SensorReading thermometer;

private:
    BoilerBench& bench_;
    std::unique_ptr<PageBench> page_;
    PlayedSensor builtin_;
    ot3::app::BoilerInput input_;
    bool is_first_ = true;
};

constexpr std::string_view kNoError = R"("uiError":"")";
constexpr std::string_view kSensorError = R"("uiError":"Sensorerror")";  // the bench leaves out blanks

}  // namespace

TEST_CASE("a thermometer falls silent: an error without the fallback, none while the built-in sensor stands in") {
    struct Case {
        bool has_fallback;
        bool builtin_works;
        std::string_view line;
        std::string_view on_screen;
    };
    constexpr std::string_view kFailed = "Sensor error";
    constexpr std::array kCases = {
        Case{.has_fallback = false, .builtin_works = true, .line = kSensorError, .on_screen = kFailed},
        Case{.has_fallback = true, .builtin_works = true, .line = kNoError, .on_screen = "Built-in sensor in use"},
        Case{.has_fallback = true, .builtin_works = false, .line = kSensorError, .on_screen = kFailed}};
    for (const Case& now : kCases) {
        CAPTURE(now.has_fallback);
        CAPTURE(now.builtin_works);
        const bool has_stand_in = now.has_fallback && now.builtin_works;
        BoilerBench::run({}, [&](BoilerBench& bench) {
            House house(bench, now.has_fallback, now.builtin_works);
            CHECK(house.tells(kNoError));
            CHECK(house.error_on_screen().empty());
            house.thermometer.good = false;
            house.live(5);
            CHECK(house.tells(now.line));
            CHECK(house.error_on_screen() == now.on_screen);
            CHECK(house.tells(R"("sensorState":"FAILED")"));  // that is the chosen sensor, whoever stands in
            // Home and "Room sensor" show a notice for it, so the silent thermometer is never kept back.
            CHECK(house.tells(R"("roomFallbackMin":0)") == has_stand_in);
            house.thermometer.good = true;
            house.live(3);
            CHECK(house.tells(kNoError));
            // The built-in sensor stands in until the thermometer has been good for five minutes (F01, no. 3).
            CHECK(house.error_on_screen() == (has_stand_in ? now.on_screen : ""));
        });
    }
}

TEST_CASE("another room source without a value so far: page and screen tell an error, though the old value is there") {
    BoilerBench::run({}, [&](BoilerBench& bench) {
        House house(bench, false, true);
        CHECK(house.error_on_screen().empty());
        CHECK(house.symbol_is_lit());
        house.thermometer = {.ready = false, .good = false, .value_c = 0.0F};
        house.live(3);
        CHECK(house.tells(kSensorError));
        CHECK(house.tells(R"("sensorState":"Waiting...")"));
        CHECK(house.error_on_screen() == "Sensor error");
        CHECK_FALSE(house.symbol_is_lit());
    });
}
