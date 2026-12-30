// Both halves of the core together, with a boiler at the other end of the UART.
#include "thermostat_core.h"

#include <doctest/doctest.h>

#include <map>

#include "../ot_boiler_word.h"
#include "control_rig.h"
#include "original_behaviour.h"
#include "ot3/ot_data_id.h"
#include "stm32_bytes.h"

namespace ot3::test {
namespace {

namespace data_id = link::data_id;

constexpr std::uint32_t kTickMs = 100;
constexpr std::uint32_t kUnixTimeS = 1'790'000'000;

/// A thermostat with a pushed room temperature and a boiler that acknowledges everything within one tick.
struct House {
    explicit House(const Kept& kept = {}, const Deviations& deviations = {}, std::uint32_t start_ms = 1000)
        : now_ms(start_ms), core(deviations, kept, start_ms, builtin, hybrid) {
        input.settings.heating.mode = control::HeatingMode::Heat;
        input.settings.sensors.room_source = control::RoomSource::Pushed;
        input.unix_time_s = kUnixTimeS;
    }

    void run(std::uint32_t duration_ms) {
        for (std::uint32_t passed_ms = 0; passed_ms < duration_ms; passed_ms += kTickMs) {
            now_ms += kTickMs;
            input.now_ms = now_ms;
            input.pushed_room_c = passed_ms % 60'000 == 0 ? std::optional(room_c) : std::nullopt;
            input.from_stm32 = to_thermostat;
            std::vector<std::uint8_t> to_stm32;
            core.step(input, to_stm32);
            input.settings_changed = false;
            to_thermostat.clear();
            for (const std::uint8_t byte : to_stm32) {
                take(byte);
            }
        }
    }
    [[nodiscard]] Requests requests() const { return core.requests(now_ms); }
    [[nodiscard]] float integral() const { return core.boiler().controller().pid().integral(); }

    float room_c = 20.0F;
    bool boiler_answers = true;
    int words = 0;
    std::map<std::uint8_t, std::uint16_t> written;  // the last value of each ID
    std::map<std::uint8_t, std::uint16_t> boiler_values = {{data_id::kBoilerConfiguration, 0x0100}};  // others: 0
    CoreInput input;
    std::uint32_t now_ms;
    FakeBuiltin builtin;
    FakeHybrid hybrid;
    ThermostatCore core;

private:
    void take(std::uint8_t byte) {
        const std::optional<link::ReceivedFrame> frame = receiver_.push(byte);
        if (!frame.has_value() || frame->id != static_cast<std::uint8_t>(link::StmMessageId::OpenThermRequest)) {
            return;
        }
        std::uint32_t word = 0;
        for (std::size_t i = frame->payload.size(); i > 0; --i) {
            word = word << 8U | frame->payload[i - 1];
        }
        ++words;
        const link::Frame request = link::parse_word(word);
        written[request.data_id] = request.data;
        const bool writes = request.type == link::MessageType::WriteData;
        const std::uint32_t reply =
            boiler_word(writes ? link::MessageType::WriteAck : link::MessageType::ReadAck, request.data_id,
                        writes ? request.data : boiler_values[request.data_id]);
        to_thermostat = boiler_answers ? Stm32Bytes::answer(reply, link::answer_status::kSuccess)
                                       : Stm32Bytes::answer(0, link::answer_status::kTimeout);
    }

    link::FrameReceiver receiver_;
    std::vector<std::uint8_t> to_thermostat;
};

TEST_CASE("core: heats a cold room and stops when the boiler is lost") {
    House house;
    house.run(60'000);
    CHECK(house.requests().heating);
    CHECK(house.written[data_id::kStatus] == 0x0300);  // heating and hot water
    CHECK(link::from_f88(house.written[data_id::kFlowSetpoint]) ==
          doctest::Approx(static_cast<double>(house.core.boiler().controller().flow_setpoint())).epsilon(0.01));
    house.boiler_answers = false;
    house.run(62'000);
    CHECK_FALSE(house.requests().heating);
    house.boiler_answers = true;
    house.run(5000);
    CHECK(house.requests().heating);
}

TEST_CASE("core: two words per second, as the device") {
    House house;
    house.run(10'000);
    const int before = house.words;
    house.run(60'000);
    CHECK(house.words - before >= 118);
    CHECK(house.words - before <= 122);
}

TEST_CASE("core: the integral outlives a restart and, with the message, a power cut") {
    House before;
    before.room_c = 18.0F;
    before.run(600'000);
    const float integral = before.integral();
    CHECK(integral > 40.0F);
    CHECK(before.core.kept().rtc_integral == doctest::Approx(static_cast<double>(integral)).epsilon(0.001));

    Kept over_restart;
    over_restart.rtc_integral = before.core.kept().rtc_integral;
    House restarted(over_restart);
    restarted.run(11'000);
    CHECK(restarted.integral() > integral - 1.0F);

    Kept over_power_cut;
    over_power_cut.retained_integral = before.core.kept().retained_integral;
    House after_power_cut(over_power_cut);
    after_power_cut.run(11'000);
    CHECK(after_power_cut.integral() > integral - 1.0F);

    House nothing_kept;
    nothing_kept.run(11'000);
    CHECK(nothing_kept.integral() < 31.0F);
}

TEST_CASE("core: two of them side by side do not disturb each other") {
    House alone;
    alone.run(120'000);
    House first;
    House second({}, as_the_original(), 4'294'900'000U);
    second.room_c = 25.0F;
    for (int i = 0; i < 1200; ++i) {
        first.run(kTickMs * 1);
        second.run(kTickMs * 1);
    }
    CHECK_FALSE(second.requests().heating);
    CHECK(first.requests().heating);
    CHECK(first.words == alone.words);
}

TEST_CASE("core: an outside temperature is remembered at once, the rest of the map every hour") {
    House house;
    house.run(1000);
    CHECK_FALSE(house.core.kept().capabilities.outside_was_not_zero);
    std::vector<std::uint8_t> none;
    const std::vector<std::uint8_t> bytes = Stm32Bytes::answer(
        boiler_word(link::MessageType::ReadAck, data_id::kOutsideTemperature, 0x0380), link::answer_status::kSuccess);
    house.input.from_stm32 = bytes;
    house.core.step(house.input, none);
    CHECK(house.core.kept().capabilities.outside_was_not_zero);
    house.run(3'600'000);
    CHECK(house.core.kept().capabilities.outside_was_not_zero);
}

/// A boiler that keeps the highest flow setpoint it was sent, also while the thermostat restarts. Its own one is 80.
struct HouseWithLimit : House {
    explicit HouseWithLimit(std::uint8_t limit_in_boiler_c, const Kept& kept = {}, const Deviations& deviations = {})
        : House(kept, deviations) {
        boiler_values[data_id::kRemoteParameters] = 0x0303;  // both setpoints can be written
        boiler_values[data_id::kChBounds] = 0x5014;          // 80 and 20
        boiler_values[data_id::kMaxChSetpoint] = static_cast<std::uint16_t>(limit_in_boiler_c << 8U);
    }

    void run_with_limit(float ch_max_c, std::uint32_t duration_ms) {
        input.settings.heating.ch_max_c = ch_max_c;
        input.settings_changed = true;
        for (std::uint32_t passed_ms = 0; passed_ms < duration_ms; passed_ms += kTickMs) {
            run(kTickMs);
            if (const auto word = written.find(data_id::kMaxChSetpoint); word != written.end() && word->second != 0) {
                boiler_values[data_id::kMaxChSetpoint] = word->second;
            }
        }
    }
    [[nodiscard]] int limit_c() { return boiler_values[data_id::kMaxChSetpoint] >> 8U; }
};

TEST_CASE("core: a CH max that was removed just before a restart does not stay in the boiler (B79)") {
    constexpr std::uint32_t kTenMinutesMs = 600'000;
    HouseWithLimit before(80);
    before.run_with_limit(55.0F, kTenMinutesMs);
    CHECK(before.limit_c() == 55);
    before.run_with_limit(0.0F, 1000);  // too short for a word with ID 57
    CHECK(before.limit_c() == 55);

    HouseWithLimit after(55, before.core.kept());
    after.run_with_limit(0.0F, kTenMinutesMs);
    CHECK(after.limit_c() == 80);
    CHECK(after.core.boiler().controller().limits().cap() == 80);

    HouseWithLimit much_later(60, after.core.kept());  // meanwhile somebody has set 60 on the boiler itself
    much_later.run_with_limit(0.0F, kTenMinutesMs);
    CHECK(much_later.limit_c() == 60);
}

TEST_CASE("core: the user's hot-water setpoint comes back when the hourly record has changed") {
    House house;
    house.input.settings.hot_water.setpoint_c = 48.0F;
    house.boiler_values[data_id::kDhwSetpoint] = 0x3700;  // 55
    const auto setpoint_c = [&house] { return house.core.boiler().link().settings.dhw_setpoint_c; };
    const auto times_back_in_an_hour = [&house, &setpoint_c] {
        int times = 0;
        for (int ticks = 0; ticks < 36'000; ++ticks) {
            const bool was_the_boilers = setpoint_c() == 55.0F;
            house.run(kTickMs);
            times += was_the_boilers && setpoint_c() == 48.0F ? 1 : 0;
        }
        return times;
    };
    house.run(600'000);
    CHECK(setpoint_c() == 55.0F);
    CHECK(times_back_in_an_hour() == 0);                          // nothing learned in the first hour
    house.boiler_values[data_id::kBoilerConfiguration] = 0x0105;  // now the boiler has a member ID
    CHECK(times_back_in_an_hour() == 1);
    CHECK(times_back_in_an_hour() == 0);
}

TEST_CASE("core: a weather service, the external sensor and an outside value that is pushed") {
    using control::OutsideSource;
    for (const OutsideSource source :
         {OutsideSource::WeatherApi, OutsideSource::OpenWeatherMap, OutsideSource::Pushed}) {
        House house;
        house.input.settings.sensors.outside_source = source;
        house.run(1000);
        house.input.weather_c = 7.5F;
        house.input.pushed_outside_c = 7.5F;
        house.run(kTickMs);
        CHECK(house.core.room().sensors().orders().outside_c == 7.5F);
    }
}

}  // namespace
}  // namespace ot3::test
