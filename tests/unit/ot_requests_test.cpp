// The words for the boiler, their order, and the console line for them.
#include "ot3/ot_requests.h"

#include <doctest/doctest.h>

#include <limits>
#include <string>

#include "ot3/ot_data_id.h"
#include "ot3/ot_frame.h"
#include "ot3/ot_schedule.h"
#include "ot3/ot_traffic.h"

namespace ot3::link {
namespace {

constexpr Requests kEverything{
    .heating = true, .hot_water = true, .cooling = true, .outside_compensation = true, .summer = true};

TEST_CASE("each request has its bit in ID 0") {
    CHECK(status_byte({}) == 0);
    CHECK(status_byte({.heating = true}) == 1);
    CHECK(status_byte({.hot_water = true}) == 2);
    CHECK(status_byte({.cooling = true}) == 4);
    CHECK(status_byte({.outside_compensation = true}) == 8);
    CHECK(status_byte({.summer = true}) == 32);
    CHECK(status_byte(kEverything) == 47);
}

TEST_CASE("a wish is granted only if the boiler has it") {
    BoilerModel boiler;
    boiler.cooling_supported = true;
    CHECK(status_byte(grant(kEverything, boiler, false)) == 47);
    boiler.cooling_supported = false;
    CHECK_FALSE(grant(kEverything, boiler, false).cooling);
    CHECK(grant(kEverything, boiler, false).hot_water);
    boiler.dhw_present = false;
    CHECK_FALSE(grant(kEverything, boiler, false).hot_water);
    CHECK(status_byte(grant({}, boiler, false)) == 0);
}

TEST_CASE("no heating and no cooling while the boiler is lost, but hot water") {
    BoilerModel boiler;
    boiler.cooling_supported = true;
    CHECK(status_byte(grant(kEverything, boiler, true)) == 42);
}

TEST_CASE("words that carry a value") {
    const RequestValues values = {.master_status = 0x03,
                                  .master_id = 11,
                                  .cooling_level_percent = 50,
                                  .max_modulation_percent = 80,
                                  .flow_setpoint_c = 40.0F,
                                  .room_target_c = 21.0F,
                                  .room_filtered_c = 20.5F,
                                  .dhw_setpoint_c = 55,
                                  .max_ch_setpoint_c = 60};
    RequestHistory history;
    const auto word = [&](std::uint8_t id) { return build_word(id, values, true, history); };
    const auto write = [](std::uint8_t id, std::uint16_t data) {
        return build_request(MessageType::WriteData, id, data);
    };
    CHECK(word(data_id::kStatus) == build_request(MessageType::ReadData, 0, 0x0300));
    CHECK(word(data_id::kFlowSetpoint) == write(1, 0x2800));
    CHECK(word(data_id::kMasterConfiguration) == write(2, 11));
    CHECK(word(data_id::kCoolingLevel) == write(7, 0x3200));
    CHECK(history.cooling_level_sent == 50);
    CHECK(word(data_id::kRoomSetpoint) == write(16, 0x1500));
    CHECK(word(data_id::kRoomTemperature) == write(24, 0x1480));
    CHECK(word(data_id::kDhwSetpoint) == write(56, 0x3700));
    CHECK(word(data_id::kMasterProtocolVersion) == write(124, 0x0433));
    CHECK(word(data_id::kMasterProduct) == write(126, 0x0101));
    CHECK(word(data_id::kBoilerTemperature) == build_request(MessageType::ReadData, 25, 0));
}

TEST_CASE("setpoints that the boiler does not let us write are read") {
    RequestHistory history;
    const RequestValues values = {.max_ch_setpoint_c = 60};
    CHECK(build_word(57, values, true, history) == build_request(MessageType::WriteData, 57, 0x3C00));
    CHECK(build_word(57, {}, true, history) == build_request(MessageType::ReadData, 57, 0));
    CHECK(build_word(56, {}, true, history) == build_request(MessageType::ReadData, 56, 0));
}

TEST_CASE("the maximum modulation is counted unless it is repeated for ever") {
    RequestHistory history;
    const RequestValues values = {.max_modulation_percent = 40};
    CHECK(build_word(14, values, false, history) == build_request(MessageType::WriteData, 14, 0x2800));
    CHECK(history.max_modulation_sent == 0);
    CHECK(build_word(14, values, true, history) == build_request(MessageType::WriteData, 14, 0x2800));
    CHECK(history.max_modulation_sent == 1);
}

std::string next_ids(Schedule& schedule, const ScheduleConditions& conditions, const CapabilityMap& map, int count) {
    std::string ids;
    for (int i = 0; i < count; ++i) {
        ids += std::to_string(schedule.next_id()) + ' ';
        schedule.advance(conditions, map);
    }
    return ids;
}

TEST_CASE("schedule: nine IDs at the start, then rounds") {
    const CapabilityMap map(true);
    Schedule schedule;
    CHECK(next_ids(schedule, {}, map, 22) == "3 2 49 57 15 124 126 6 48 0 25 1 17 56 0 25 1 17 26 0 25 1 ");
}

TEST_CASE("schedule: faults and cooling have a place in each round, faults first") {
    const CapabilityMap map(true);
    Schedule schedule;
    (void)next_ids(schedule, {}, map, 9);
    CHECK(next_ids(schedule, {.boiler_fault = true, .cooling_in_use = true}, map, 6) == "0 25 1 17 56 5 ");
    CHECK(next_ids(schedule, {.cooling_in_use = true}, map, 6) == "0 25 1 17 26 7 ");

    CapabilityMap without_cooling(true);
    for (int i = 0; i < 3; ++i) {
        without_cooling.learn({.type = MessageType::UnknownDataId, .data_id = data_id::kCoolingLevel});
    }
    CHECK(next_ids(schedule, {.cooling_in_use = true}, without_cooling, 6) == "0 25 1 17 32 0 ");
}

TEST_CASE("schedule: IDs that the boiler does not know or that are left out are skipped") {
    CapabilityMap map(true);
    (void)map.load({.unsupported = 0b1100'0000}, 0);  // 26 and 32
    Schedule schedule;
    (void)next_ids(schedule, {}, map, 9);
    const ScheduleConditions conditions = {.leave_out_max_modulation = true, .leave_out_dhw_setpoint = true};
    // A place that is left out goes on with the next entry of the round, not with the next slow ID.
    CHECK(next_ids(schedule, conditions, map, 13) == "0 25 1 17 0 25 1 17 0 25 1 17 28 ");
}

TEST_CASE("B13: the room temperature has no turn until there is one") {
    const CapabilityMap map(true);
    Schedule schedule;
    (void)next_ids(schedule, {}, map, 9);
    CHECK(next_ids(schedule, {.leave_out_room_temperature = true}, map, 200).find(" 24 ") == std::string::npos);
    CHECK(next_ids(schedule, {}, map, 200).find(" 24 ") != std::string::npos);
}

TEST_CASE("B81: the console line shows all 8 digits") {
    CHECK(TrafficLine({.word = 0x1001'2800, .from_boiler = false}, true).text() == "T10012800\n");
    CHECK(TrafficLine({.word = 0x0003'0000, .from_boiler = true}, true).text() == "B00030000\n");
    CHECK(TrafficLine({.word = 0, .from_boiler = true}, true).text() == "B00000000\n");
}

TEST_CASE("B81: the original leaves out leading zeros, down to four digits") {
    CHECK(TrafficLine({.word = 0x1001'2800, .from_boiler = false}, false).text() == "T10012800\n");
    CHECK(TrafficLine({.word = 0x0003'0000, .from_boiler = true}, false).text() == "B30000\n");
    CHECK(TrafficLine({.word = 0x0000'0300, .from_boiler = false}, false).text() == "T0300\n");
    CHECK(TrafficLine({.word = 0, .from_boiler = true}, false).text() == "B0000\n");
}

}  // namespace
}  // namespace ot3::link
