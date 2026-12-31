#include "ot3/ot_answers.h"

#include <doctest/doctest.h>

#include <array>
#include <limits>

#include "../ot_boiler_word.h"
#include "original_behaviour.h"
#include "ot3/ot_data_id.h"
#include "ot3/ot_setpoint_writers.h"

namespace ot3::link {
namespace {

void acknowledge(BoilerModel& boiler, std::uint8_t data_id, std::uint16_t data) {
    evaluate_answer({.type = MessageType::ReadAck, .data_id = data_id, .data = data}, Deviations{}, boiler);
}

TEST_CASE("accepted are words with good parity and the type of an answer") {
    CHECK(is_accepted_answer(test::boiler_word(MessageType::ReadAck, 25, 1)));
    CHECK(is_accepted_answer(test::boiler_word(MessageType::UnknownDataId, 25, 1)));
    CHECK_FALSE(is_accepted_answer(test::boiler_word(MessageType::ReadAck, 25, 1) ^ 1U));
    CHECK_FALSE(is_accepted_answer(test::boiler_word(MessageType::Reserved, 25, 1)));
    CHECK_FALSE(is_accepted_answer(0));
}

TEST_CASE("status flags change after two equal answers") {
    BoilerModel boiler;
    acknowledge(boiler, data_id::kStatus, 0x007F);
    CHECK_FALSE(boiler.flame);
    acknowledge(boiler, data_id::kStatus, 0x007F);
    CHECK(boiler.fault);
    CHECK(boiler.ch_active);
    CHECK(boiler.dhw_active);
    CHECK(boiler.flame);
    CHECK(boiler.cooling_active);
    CHECK(boiler.ch2_active);
    CHECK(boiler.diagnostic);
    acknowledge(boiler, data_id::kStatus, 0x0008);
    CHECK(boiler.fault);
    acknowledge(boiler, data_id::kStatus, 0x0008);
    CHECK_FALSE(boiler.fault);
    CHECK_FALSE(boiler.ch_active);
    CHECK(boiler.flame);
}

TEST_CASE("each status bit has its own flag") {
    const std::array<bool BoilerModel::*, 7> flags = {
        &BoilerModel::fault,          &BoilerModel::ch_active,  &BoilerModel::dhw_active, &BoilerModel::flame,
        &BoilerModel::cooling_active, &BoilerModel::ch2_active, &BoilerModel::diagnostic,
    };
    for (std::size_t bit = 0; bit < flags.size(); ++bit) {
        BoilerModel boiler;
        acknowledge(boiler, data_id::kStatus, static_cast<std::uint16_t>(1U << bit));
        acknowledge(boiler, data_id::kStatus, static_cast<std::uint16_t>(1U << bit));
        for (std::size_t other = 0; other < flags.size(); ++other) {
            CHECK(boiler.*flags.at(other) == (other == bit));
        }
    }
}

TEST_CASE("boiler configuration") {
    BoilerModel boiler;
    acknowledge(boiler, data_id::kBoilerConfiguration, 0x1E0B);
    CHECK_FALSE(boiler.dhw_present);
    CHECK(boiler.on_off_only);
    CHECK(boiler.cooling_supported);
    CHECK(boiler.dhw_storage_tank);
    CHECK(boiler.low_load);
    CHECK(boiler.member_id == 11);
    acknowledge(boiler, data_id::kBoilerProduct, 0x1199);
    CHECK(boiler.product_type == 0x11);
    CHECK(boiler_identity(boiler) == 0x0B11);
}

TEST_CASE("a setpoint can be written if it is both transferred and writable") {
    BoilerModel boiler;
    acknowledge(boiler, data_id::kRemoteParameters, 0x0303);
    CHECK(boiler.dhw_setpoint_writable);
    CHECK(boiler.max_ch_setpoint_writable);
    acknowledge(boiler, data_id::kRemoteParameters, 0x0102);
    CHECK_FALSE(boiler.dhw_setpoint_writable);
    CHECK_FALSE(boiler.max_ch_setpoint_writable);
    acknowledge(boiler, data_id::kRemoteParameters, 0x0201);
    CHECK_FALSE(boiler.dhw_setpoint_writable);
    CHECK_FALSE(boiler.max_ch_setpoint_writable);
}

TEST_CASE("capacity is taken only if both numbers are plausible") {
    BoilerModel boiler;
    acknowledge(boiler, data_id::kCapacity, 0x1814);
    CHECK(boiler.capacity_kw == 24);
    CHECK(boiler.min_modulation_percent == 20);
    for (const std::uint16_t implausible : std::array<std::uint16_t, 3>{0x0314, 0x6514, 0x2051}) {
        acknowledge(boiler, data_id::kCapacity, implausible);
        CHECK(boiler.capacity_kw == 24);
        CHECK(boiler.min_modulation_percent == 20);
    }
    acknowledge(boiler, data_id::kCapacity, 0x0450);
    CHECK(boiler.capacity_kw == 4);
    acknowledge(boiler, data_id::kCapacity, 0x6400);
    CHECK(boiler.capacity_kw == 100);
}

TEST_CASE("temperatures and pressure") {
    BoilerModel boiler;
    acknowledge(boiler, data_id::kBoilerTemperature, 0x2880);
    acknowledge(boiler, data_id::kReturnTemperature, 0x1E00);
    acknowledge(boiler, data_id::kDhwTemperature, 0x3000);
    acknowledge(boiler, data_id::kDhw2Temperature, 0x3100);
    acknowledge(boiler, data_id::kOutsideTemperature, 0xFB00);
    acknowledge(boiler, data_id::kPressure, 0x0180);
    acknowledge(boiler, data_id::kExhaustTemperature, 0xFFFE);
    CHECK(boiler.flow_c.value == 40.5F);
    CHECK(boiler.return_c.value == 30.0F);
    CHECK(boiler.dhw_c.value == 48.0F);
    CHECK(boiler.dhw2_c.value == 49.0F);
    CHECK(boiler.outside_c.value == -5.0F);
    CHECK(boiler.pressure_bar.value == 1.5F);
    CHECK(boiler.exhaust_c == -2);
}

TEST_CASE("DATA-INVALID clears an f8.8 value and nothing else, UNKNOWN changes nothing") {
    BoilerModel boiler;
    acknowledge(boiler, data_id::kBoilerTemperature, 0x2880);
    acknowledge(boiler, data_id::kModulation, 0x3200);
    evaluate_answer({.type = MessageType::UnknownDataId, .data_id = data_id::kBoilerTemperature}, Deviations{}, boiler);
    evaluate_answer({.type = MessageType::DataInvalid, .data_id = data_id::kModulation}, Deviations{}, boiler);
    CHECK(boiler.flow_c.value == 40.5F);
    CHECK(boiler.modulation_percent == 50);
    evaluate_answer({.type = MessageType::DataInvalid, .data_id = data_id::kBoilerTemperature}, Deviations{}, boiler);
    CHECK(boiler.flow_c.value == 0.0F);
    CHECK(boiler.flow_c.state == ValueState::NoValue);
}

TEST_CASE("B80: DATA-INVALID means no value until the next good answer") {
    const Frame invalid = {.type = MessageType::DataInvalid, .data_id = data_id::kPressure};
    BoilerModel ours;
    BoilerModel original;
    CHECK(ours.pressure_bar.state == ValueState::NeverSent);
    acknowledge(ours, data_id::kPressure, 0x0180);
    CHECK(ours.pressure_bar.state == ValueState::Valid);
    evaluate_answer(invalid, Deviations{}, ours);
    evaluate_answer(invalid, test::as_the_original(), original);
    CHECK(ours.pressure_bar.state == ValueState::NoValue);
    CHECK(original.pressure_bar.state == ValueState::Valid);
    acknowledge(ours, data_id::kPressure, 0);
    CHECK(ours.pressure_bar.state == ValueState::Valid);
}

TEST_CASE("only a read outside temperature other than 0 shows that there is a sensor") {
    const Frame shown = {.type = MessageType::ReadAck, .data_id = data_id::kOutsideTemperature, .data = 0xFFFF};
    CHECK(shows_outside_sensor(shown));
    CHECK_FALSE(shows_outside_sensor({.type = shown.type, .data_id = shown.data_id, .data = 0}));
    CHECK_FALSE(shows_outside_sensor({.type = shown.type, .data_id = data_id::kPressure, .data = shown.data}));
    CHECK_FALSE(shows_outside_sensor({.type = MessageType::WriteAck, .data_id = shown.data_id, .data = shown.data}));
    CHECK_FALSE(shows_outside_sensor({.type = MessageType::DataInvalid, .data_id = shown.data_id, .data = shown.data}));
}

TEST_CASE("B146: a range for hot water counts only if it can be true") {
    struct Row {
        std::uint16_t data;  // upper and lower end
        bool is_believable;
    };
    constexpr std::array<Row, 11> kRows = {{{0x3C28, true},
                                            {0x1F00, true},
                                            {0x1E00, false},
                                            {0x643C, true},
                                            {0x653C, false},
                                            {0x643D, false},
                                            {0x3C3C, false},
                                            {0x283C, false},
                                            {0x0000, false},
                                            {0xFFFF, false},
                                            {0x46FF, false}}};
    for (const Row& row : kRows) {
        CAPTURE(row.data);
        const Frame answer = {.type = MessageType::ReadAck, .data_id = data_id::kDhwBounds, .data = row.data};
        BoilerModel boiler;
        evaluate_answer(answer, test::only(&Deviations::dhw_setpoint_within_range), boiler);
        CHECK(boiler.dhw_range_is_known == row.is_believable);
        CHECK(boiler.dhw_upper_c == (row.is_believable ? high_byte(row.data) : 70));
        CHECK(boiler.dhw_lower_c == (row.is_believable ? low_byte(row.data) : 30));
        BoilerModel original;
        evaluate_answer(answer, test::as_the_original(), original);
        CHECK_FALSE(original.dhw_range_is_known);
        CHECK(original.dhw_upper_c == high_byte(row.data));
        CHECK(original.dhw_lower_c == low_byte(row.data));
    }
}

TEST_CASE("B146: after a range that cannot be true the one before still counts") {
    BoilerModel boiler;
    for (const std::uint16_t data : std::array<std::uint16_t, 2>{0x3C28, 0x0000}) {
        evaluate_answer({.type = MessageType::ReadAck, .data_id = data_id::kDhwBounds, .data = data}, {}, boiler);
        CHECK(boiler.dhw_range_is_known);
        CHECK(boiler.dhw_lower_c == 40);
        CHECK(boiler.dhw_upper_c == 60);
        boiler.dhw_setpoint_writable = true;
        CHECK(DhwSetpointWriter({}).next_value(80.0F, DhwBoost(true), boiler, 0) == 60);
    }
}

TEST_CASE("B146: the user can choose from 30 to 80, or what the boiler takes of it") {
    const auto choice = [](std::uint16_t data, const Deviations& deviations) {
        BoilerModel boiler;
        evaluate_answer({.type = MessageType::ReadAck, .data_id = data_id::kDhwBounds, .data = data}, deviations,
                        boiler);
        const DhwRange range = dhw_setpoint_choice(boiler);
        return std::array{range.lower_c, range.upper_c};
    };
    CHECK(choice(0x4128, {}) == std::array<std::uint8_t, 2>{40, 65});
    CHECK(choice(0x5A14, {}) == std::array<std::uint8_t, 2>{30, 80});
    CHECK(choice(0x0000, {}) == std::array<std::uint8_t, 2>{30, 80});
    CHECK(choice(0x4128, test::as_the_original()) == std::array<std::uint8_t, 2>{30, 80});
}

TEST_CASE("limits of the boiler") {
    BoilerModel boiler;
    acknowledge(boiler, data_id::kDhwBounds, 0x4128);
    CHECK(boiler.dhw_upper_c == 65);
    CHECK(boiler.dhw_lower_c == 40);
    acknowledge(boiler, data_id::kChBounds, 0x640B);
    CHECK(boiler.ch_upper_c == 100);
    CHECK(boiler.ch_lower_c == 11);
    acknowledge(boiler, data_id::kChBounds, 0x650A);
    CHECK(boiler.ch_upper_c == 100);
    CHECK(boiler.ch_lower_c == 11);
}

TEST_CASE("the highest flow setpoint is taken from a read only") {
    BoilerModel boiler;
    const Frame read = {.type = MessageType::ReadAck, .data_id = data_id::kMaxChSetpoint, .data = 0x3C00};
    const Frame written = {.type = MessageType::WriteAck, .data_id = data_id::kMaxChSetpoint, .data = 0x3200};
    evaluate_answer(written, Deviations{}, boiler);
    CHECK(boiler.max_ch_setpoint_c == 80);  // the control needs a number
    CHECK_FALSE(told_max_ch_setpoint_c(boiler).has_value());
    evaluate_answer(read, Deviations{}, boiler);
    CHECK(told_max_ch_setpoint_c(boiler) == 60);
    evaluate_answer(written, Deviations{}, boiler);
    CHECK(boiler.max_ch_setpoint_c == 60);
    acknowledge(boiler, data_id::kMaxChSetpoint, 0x0A00);
    CHECK(boiler.max_ch_setpoint_c == 60);
    CHECK(is_ch_limit_answer(read));
    CHECK_FALSE(is_ch_limit_answer(written));
}

TEST_CASE("answers that make the control set its limits again") {
    CHECK(is_ch_limit_answer({.type = MessageType::ReadAck, .data_id = data_id::kChBounds}));
    CHECK(is_ch_limit_answer({.type = MessageType::WriteAck, .data_id = data_id::kChBounds}));
    CHECK_FALSE(is_ch_limit_answer({.type = MessageType::UnknownDataId, .data_id = data_id::kChBounds}));
    CHECK_FALSE(is_ch_limit_answer({.type = MessageType::ReadAck, .data_id = data_id::kDhwBounds}));
}

TEST_CASE("an impossible highest flow setpoint does not make the control set its limits again") {
    const auto counts = [](std::uint8_t limit_c) {
        return is_ch_limit_answer({
            .type = MessageType::ReadAck,
            .data_id = data_id::kMaxChSetpoint,
            .data = from_high_byte(limit_c),
        });
    };
    for (const std::uint8_t impossible_c : std::to_array<std::uint8_t>({0, 5, 10, 101, 200})) {
        CAPTURE(impossible_c);
        CHECK_FALSE(counts(impossible_c));
    }
    CHECK(counts(11));
    CHECK(counts(100));
}

TEST_CASE("the upper limit of the flow is told once the boiler has sent a possible one") {
    BoilerModel boiler;
    acknowledge(boiler, data_id::kChBounds, 0x0000);
    CHECK_FALSE(told_ch_upper_c(boiler).has_value());
    CHECK(boiler.ch_upper_c == 80);  // the control needs a number
    acknowledge(boiler, data_id::kChBounds, 0x4B1E);
    CHECK(told_ch_upper_c(boiler) == 75);
}

TEST_CASE("a counter is told once the boiler has sent it, also with 0") {
    BoilerModel boiler;
    CHECK_FALSE(told_burner_starts(boiler).has_value());
    CHECK_FALSE(told_burner_hours(boiler).has_value());
    acknowledge(boiler, data_id::kBurnerStarts, 0);
    CHECK(told_burner_starts(boiler) == 0);
    CHECK_FALSE(told_burner_hours(boiler).has_value());
    acknowledge(boiler, data_id::kBurnerHours, 1234);
    CHECK(told_burner_hours(boiler) == 1234);
}

TEST_CASE("counters, faults and version") {
    BoilerModel boiler;
    acknowledge(boiler, data_id::kBurnerStarts, 65'535);
    acknowledge(boiler, data_id::kBurnerHours, 1234);
    acknowledge(boiler, data_id::kFaultFlags, 0x0407);
    acknowledge(boiler, data_id::kBoilerProtocolVersion, 0x0240);
    acknowledge(boiler, 200, 0xFFFF);
    CHECK(boiler.burner_starts == 65'535);
    CHECK(boiler.burner_hours == 1234);
    CHECK(boiler.fault_flags == 4);
    CHECK(boiler.oem_fault == 7);
    CHECK(boiler.protocol_version == 2.25F);
}

}  // namespace
}  // namespace ot3::link
