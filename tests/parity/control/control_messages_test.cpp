// 01-messages.json and the boost of 01-longruns.json with every deviation off: what the control decides, in the words
// that the link builds from it.
#include <array>
#include <cstdint>
#include <ctime>
#include <string>
#include <vector>

#include "control_bench.h"
#include "original_behaviour.h"
#include "ot3/legionella_run.h"
#include "ot3/ot_data_id.h"

namespace {

using namespace ot3::control;
using ot3::json::Value;
using ot3::link::BoilerModel;
using ot3::link::DhwBoost;
using ot3::test::as_the_original;
using ot3::test::Bench;
using ot3::test::Comparison;
using ot3::test::float_of;
using ot3::test::load_vectors;
using ot3::test::word_with;
namespace data_id = ot3::link::data_id;

/// The word for ID 56 while hot water is on.
std::string hot_water_word(bool writable, float own_setpoint_c, const DhwBoost& boost, std::uint32_t now_ms) {
    BoilerModel boiler;
    boiler.dhw_setpoint_writable = writable;
    ot3::link::DhwSetpointWriter writer(as_the_original());
    return word_with(data_id::kDhwSetpoint,
                     {.dhw_setpoint_c = writer.next_value(own_setpoint_c, boost, boiler, now_ms)});
}

TEST_CASE("01-messages.json: setpoints") {
    const Value vectors = load_vectors("01-messages.json");
    Comparison comparison;
    std::size_t row = 0;
    for (const Value& entry : vectors["setpoints"]["rows"].items()) {
        comparison.at("setpoints", row++);
        const float value_c = float_of(entry[0]);
        comparison.same("ID 1", entry[1].text(), word_with(data_id::kFlowSetpoint, {.flow_setpoint_c = value_c}));
        comparison.same("ID 16", entry[2].text(), word_with(data_id::kRoomSetpoint, {.room_target_c = value_c}));
        comparison.same("ID 24", entry[3].text(), word_with(data_id::kRoomTemperature, {.room_filtered_c = value_c}));
    }
    comparison.finish(156);
}

TEST_CASE("01-messages.json: hot water") {
    const Value vectors = load_vectors("01-messages.json");
    Comparison comparison;
    std::size_t row = 0;
    for (const Value& entry : vectors["dhw"]["rows"].items()) {
        comparison.at("dhw", row++);
        const bool writable = entry[0].number() != 0;
        comparison.same("ID 56", entry[2].text(), hot_water_word(writable, float_of(entry[1]), DhwBoost(false), 5000));
    }
    comparison.finish(22);
}

TEST_CASE("01-messages.json: highest flow setpoint") {
    const Value vectors = load_vectors("01-messages.json");
    Comparison comparison;
    std::size_t row = 0;
    for (const Value& entry : vectors["max_ch"]["rows"].items()) {
        comparison.at("max_ch", row++);
        Bench bench(as_the_original(), 5000);
        bench.settings.heating.ch_max_c = float_of(entry[1]);
        bench.settings_pass();
        bench.control_step();
        BoilerModel boiler;
        boiler.max_ch_setpoint_writable = entry[0].number() != 0;
        ot3::link::ChLimitWriter writer(as_the_original());
        for (const std::size_t request : {std::size_t{2}, std::size_t{3}}) {  // reading and writing alternate
            const auto value = writer.next_value(bench.boiler.link().settings.max_ch_setpoint_c, boiler);
            comparison.same("ID 57", entry[request].text(),
                            word_with(data_id::kMaxChSetpoint, {.max_ch_setpoint_c = value}));
        }
    }
    comparison.finish(20);
}

TEST_CASE("01-messages.json: status") {
    const Value vectors = load_vectors("01-messages.json");
    Comparison comparison;
    std::size_t row = 0;
    for (const Value& entry : vectors["status"]["rows"].items()) {
        comparison.at("status", row++);
        RequestInputs inputs;
        inputs.mode.ch_enable = entry[0].number() != 0;
        inputs.mode.manual = entry[5].number() != 0;
        inputs.flow_c = float_of(entry[1]);
        inputs.hot_water_enabled = entry[2].number() != 0;
        inputs.algorithm = static_cast<Algorithm>(entry[4].integer<int>());
        BoilerModel boiler;
        boiler.dhw_present = entry[3].number() != 0;
        const ot3::Requests granted = ot3::link::grant(decide_requests(inputs), boiler, false);
        comparison.same("ID 0", entry[6].text(),
                        word_with(data_id::kStatus, {.master_status = ot3::link::status_byte(granted)}));
    }
    comparison.finish(144);
}

/// "Sat 2027-01-09 01:00" as seconds since 1970, without any time zone.
std::time_t seconds_from(const std::string& text) {
    std::tm time{};
    time.tm_year = std::stoi(text.substr(4, 4)) - 1900;
    time.tm_mon = std::stoi(text.substr(9, 2)) - 1;
    time.tm_mday = std::stoi(text.substr(12, 2));
    time.tm_hour = std::stoi(text.substr(15, 2));
    time.tm_min = std::stoi(text.substr(18, 2));
    return timegm(&time);
}

LocalTime local_time(std::time_t seconds) {
    std::tm time{};
    REQUIRE(gmtime_r(&seconds, &time) != nullptr);
    return {.valid = true,
            .weekday = static_cast<std::uint8_t>(time.tm_wday),
            .hour = static_cast<std::uint8_t>(time.tm_hour),
            .day_of_year = static_cast<std::uint16_t>(time.tm_yday)};
}

TEST_CASE("01-messages.json: legionella") {
    constexpr int kMinutes = ((7 * 24) + 4) * 60;
    const Value vectors = load_vectors("01-messages.json");
    Comparison comparison;
    for (const Value& entry : vectors["legionella"]["rows"].items()) {
        const float own_setpoint_c = float_of(entry[7]);
        LegionellaRun legionella(as_the_original());
        legionella.apply({.enabled = true,
                          .setpoint_c = own_setpoint_c,
                          .legionella_boost = entry[2].number() != 0,
                          .legionella_weekday = entry[3].integer<std::uint8_t>()});
        const HotWaterAbilities boiler{.has_tank = entry[4].number() != 0,
                                       .setpoint_writable = entry[5].number() != 0,
                                       .highest_setpoint_c = entry[6].integer<std::uint8_t>()};
        DhwBoost boost(false);
        const std::time_t start = seconds_from(entry[1].text());
        const std::vector<Value>& changes = entry[8].items();
        std::size_t next = 0;
        std::uint32_t now_ms = 5000;
        for (int minute = 0; minute < kMinutes; ++minute, now_ms += 60'000) {
            const LocalTime time = local_time(start + (minute * std::time_t{60}));
            if (legionella.check(now_ms, time, boiler) == LegionellaRun::Check::Due) {
                boost.start(now_ms, LegionellaRun::kMinutes, LegionellaRun::kSetpointC);
            }
            if (next < changes.size() && changes[next][0].integer<int>() == minute) {
                ++next;
            }
            comparison.at(entry[0].text(), static_cast<std::size_t>(minute));
            comparison.same("ID 56", changes[next - 1][1].text(),
                            hot_water_word(boiler.setpoint_writable, own_setpoint_c, boost, now_ms));
        }
        CHECK(next == changes.size());
    }
    comparison.finish(92'880);
}

TEST_CASE("01-messages.json: remote override") {
    const Value vectors = load_vectors("01-messages.json");
    Comparison comparison;
    Bench bench(as_the_original(), 5000);
    bench.settings.sensors.room_source = RoomSource::Pushed;
    bench.settings.heating.room_setpoint_c = 20.0F;
    bench.settings_pass();
    std::size_t row = 0;
    for (const Value& entry : vectors["remote_override"]["rows"].items()) {
        comparison.at("remote_override", row++);
        (void)bench.sensors.pushed_room().push(bench.clock_ms + 1000, 19.0F);
        bench.pass(entry[0]);
        const ot3::link::RoomTarget& target = bench.boiler.link().room_target;
        comparison.same("target", entry[1], target.target_c());
        comparison.same("remote setpoint", entry[2], target.remote().active_c);
        comparison.same("ID 16", entry[3].text(),
                        word_with(data_id::kRoomSetpoint, {.room_target_c = target.target_c()}));
    }
    comparison.finish(96);
}

TEST_CASE("01-longruns.json: boost") {
    constexpr std::uint32_t kStartMs = 5000;
    constexpr double kCounterRange = 4294967296.0;
    const Value vectors = load_vectors("01-longruns.json");
    Comparison comparison;
    DhwBoost boost(false);
    boost.start(kStartMs, 60, 65.0F);
    std::size_t row = 0;
    for (const Value& entry : vectors["boost"]["rows"].items()) {
        comparison.at("boost", row++);
        const double since_ms = entry[0].number();
        const auto counter = static_cast<std::uint32_t>(since_ms < kCounterRange ? since_ms : since_ms - kCounterRange);
        const std::uint32_t now_ms = kStartMs + counter;
        boost.update(now_ms);
        comparison.same("ID 56", entry[1].text(), hot_water_word(true, defaults::kHotWaterSetpointC, boost, now_ms));
    }
    comparison.finish(11);
}

}  // namespace
