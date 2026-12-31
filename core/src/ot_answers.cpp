#include "ot3/ot_answers.h"

#include <algorithm>
#include <limits>

#include "ot3/ot_data_id.h"

namespace ot3::link {

namespace {

// Plausible ranges (spec 02, 4.9).
constexpr std::uint8_t kMinLimitC = 11;
constexpr std::uint8_t kMaxLimitC = 100;
constexpr std::uint8_t kMinCapacityKw = 4;
constexpr std::uint8_t kMaxCapacityKw = 100;
constexpr std::uint8_t kMaxMinModulationPercent = 80;

constexpr float kVersionPerUnit = 256.0F;
constexpr unsigned kIdentityShift = 8;

// Bits of ID 0.
constexpr unsigned kChActiveBit = 1;
constexpr unsigned kDhwActiveBit = 2;
constexpr unsigned kFlameBit = 3;

// Bits of ID 0 and ID 3 beyond the first two.
constexpr unsigned kBit3 = 3;
constexpr unsigned kBit4 = 4;
constexpr unsigned kBit5 = 5;
constexpr unsigned kBit6 = 6;

bool has_bit(std::uint8_t flags, unsigned bit) {
    return ((std::uint32_t{flags} >> bit) & 1U) != 0;
}

bool is_plausible_limit(std::uint8_t limit_c) {
    return limit_c >= kMinLimitC && limit_c <= kMaxLimitC;
}

/// The f8.8 value that an ID carries, or null if it carries something else.
BoilerValue* f88_value_of(BoilerModel& boiler, std::uint8_t data_id) {
    switch (data_id) {
        case data_id::kPressure:
            return &boiler.pressure_bar;
        case data_id::kBoilerTemperature:
            return &boiler.flow_c;
        case data_id::kDhwTemperature:
            return &boiler.dhw_c;
        case data_id::kOutsideTemperature:
            return &boiler.outside_c;
        case data_id::kReturnTemperature:
            return &boiler.return_c;
        case data_id::kDhw2Temperature:
            return &boiler.dhw2_c;
        default:
            return nullptr;
    }
}

void take_status(BoilerModel& boiler, std::uint8_t status) {
    const bool is_confirmed = boiler.last_status == status;
    boiler.last_status = status;
    if (!is_confirmed) {
        return;
    }
    boiler.fault = has_bit(status, 0);
    boiler.ch_active = has_bit(status, kChActiveBit);
    boiler.dhw_active = has_bit(status, kDhwActiveBit);
    boiler.flame = has_bit(status, kFlameBit);
    boiler.cooling_active = has_bit(status, kBit4);
    boiler.ch2_active = has_bit(status, kBit5);
    boiler.diagnostic = has_bit(status, kBit6);
}

void take_configuration(BoilerModel& boiler, std::uint8_t flags, std::uint8_t member_id) {
    boiler.dhw_present = has_bit(flags, 0);
    boiler.on_off_only = has_bit(flags, 1);
    boiler.cooling_supported = has_bit(flags, 2);
    boiler.dhw_storage_tank = has_bit(flags, kBit3);
    boiler.low_load = has_bit(flags, kBit4);
    boiler.member_id = member_id;
}

void take_remote_parameters(BoilerModel& boiler, std::uint8_t transfer, std::uint8_t write) {
    boiler.dhw_setpoint_writable = has_bit(transfer, 0) && has_bit(write, 0);
    boiler.max_ch_setpoint_writable = has_bit(transfer, 1) && has_bit(write, 1);
}

void take_capacity(BoilerModel& boiler, std::uint8_t capacity_kw, std::uint8_t min_modulation_percent) {
    if (capacity_kw >= kMinCapacityKw && capacity_kw <= kMaxCapacityKw &&
        min_modulation_percent <= kMaxMinModulationPercent) {
        boiler.capacity_kw = capacity_kw;
        boiler.min_modulation_percent = min_modulation_percent;
    }
}

void take_ch_bounds(BoilerModel& boiler, std::uint8_t upper_c, std::uint8_t lower_c) {
    if (is_plausible_limit(upper_c)) {
        boiler.ch_upper_c = upper_c;
        boiler.ch_upper_is_known = true;
    }
    if (is_plausible_limit(lower_c)) {
        boiler.ch_lower_c = lower_c;
    }
}

void take_max_ch_setpoint(BoilerModel& boiler, MessageType type, std::uint8_t limit_c) {
    if (type == MessageType::ReadAck && is_plausible_limit(limit_c)) {
        boiler.max_ch_setpoint_c = limit_c;
        boiler.max_ch_setpoint_is_known = true;
    }
}

/// A range that cannot be true would keep hot water cold, or make it hotter than the user wants.
bool is_believable(const DhwRange& range) {
    constexpr std::uint8_t kHighestUpperC = 100;
    constexpr std::uint8_t kLowestUpperC = 31;
    constexpr std::uint8_t kHighestLowerC = 60;
    return range.lower_c < range.upper_c && range.lower_c <= kHighestLowerC && range.upper_c >= kLowestUpperC &&
           range.upper_c <= kHighestUpperC;
}

void take_dhw_range(BoilerModel& boiler, const DhwRange& range, bool must_be_believable) {
    if (must_be_believable && !is_believable(range)) {
        return;
    }
    boiler.dhw_upper_c = range.upper_c;
    boiler.dhw_lower_c = range.lower_c;
    boiler.dhw_range_is_known = must_be_believable;
}

/// READ-ACK or WRITE-ACK of an ID that does not carry an f8.8 value.
void take_other(const Frame& answer, const Deviations& deviations, BoilerModel& boiler) {
    const std::uint8_t high = high_byte(answer.data);
    const std::uint8_t low = low_byte(answer.data);
    switch (answer.data_id) {
        case data_id::kStatus:
            take_status(boiler, low);
            break;
        case data_id::kBoilerConfiguration:
            take_configuration(boiler, high, low);
            break;
        case data_id::kFaultFlags:
            boiler.fault_flags = high;
            boiler.oem_fault = low;
            break;
        case data_id::kRemoteParameters:
            take_remote_parameters(boiler, high, low);
            break;
        case data_id::kCapacity:
            take_capacity(boiler, high, low);
            break;
        case data_id::kModulation:
            boiler.modulation_percent = high;
            break;
        case data_id::kExhaustTemperature:
            boiler.exhaust_c = static_cast<std::int16_t>(answer.data);
            break;
        case data_id::kDhwBounds:
            take_dhw_range(boiler, {.lower_c = low, .upper_c = high}, deviations.dhw_setpoint_within_range);
            break;
        case data_id::kChBounds:
            take_ch_bounds(boiler, high, low);
            break;
        case data_id::kMaxChSetpoint:
            take_max_ch_setpoint(boiler, answer.type, high);
            break;
        case data_id::kBurnerStarts:
            boiler.burner_starts = answer.data;
            boiler.burner_starts_are_known = true;
            break;
        case data_id::kBurnerHours:
            boiler.burner_hours = answer.data;
            boiler.burner_hours_are_known = true;
            break;
        case data_id::kBoilerProtocolVersion:
            boiler.protocol_version = static_cast<float>(answer.data) / kVersionPerUnit;
            break;
        case data_id::kBoilerProduct:
            boiler.product_type = high;
            break;
        default:
            break;
    }
}

}  // namespace

float told_number(const BoilerValue& from) {
    return from.state == ValueState::Valid ? from.value : std::numeric_limits<float>::quiet_NaN();
}

std::optional<std::uint8_t> told_max_ch_setpoint_c(const BoilerModel& boiler) {
    return boiler.max_ch_setpoint_is_known ? std::optional(boiler.max_ch_setpoint_c) : std::nullopt;
}

std::optional<std::uint8_t> told_ch_upper_c(const BoilerModel& boiler) {
    return boiler.ch_upper_is_known ? std::optional(boiler.ch_upper_c) : std::nullopt;
}

std::optional<std::uint16_t> told_burner_starts(const BoilerModel& boiler) {
    return boiler.burner_starts_are_known ? std::optional(boiler.burner_starts) : std::nullopt;
}

std::optional<std::uint16_t> told_burner_hours(const BoilerModel& boiler) {
    return boiler.burner_hours_are_known ? std::optional(boiler.burner_hours) : std::nullopt;
}

std::uint16_t boiler_identity(const BoilerModel& boiler) {
    return static_cast<std::uint16_t>((std::uint32_t{boiler.member_id} << kIdentityShift) | boiler.product_type);
}

DhwRange dhw_setpoint_choice(const BoilerModel& boiler) {
    if (!boiler.dhw_range_is_known) {
        return kDhwSetpointChoice;
    }
    return {
        .lower_c = std::max(kDhwSetpointChoice.lower_c, boiler.dhw_lower_c),
        .upper_c = std::min(kDhwSetpointChoice.upper_c, boiler.dhw_upper_c),
    };
}

bool is_accepted_answer(std::uint32_t word) {
    return has_good_parity(word) && parse_word(word).type >= MessageType::ReadAck;
}

BurnBits burn_bits(const BoilerModel& boiler) {
    const std::uint8_t latest = boiler.last_status.value_or(0);
    return {
        .flame = boiler.flame || has_bit(latest, kFlameBit),
        .ch_active = boiler.ch_active || has_bit(latest, kChActiveBit),
        .dhw_active = boiler.dhw_active || has_bit(latest, kDhwActiveBit),
    };
}

bool shows_outside_sensor(const Frame& answer) {
    return answer.type == MessageType::ReadAck && answer.data_id == data_id::kOutsideTemperature && answer.data != 0;
}

void evaluate_answer(const Frame& answer, const Deviations& deviations, BoilerModel& boiler) {
    BoilerValue* const measured = f88_value_of(boiler, answer.data_id);
    if (is_acknowledge(answer.type)) {
        if (measured == nullptr) {
            take_other(answer, deviations, boiler);
            return;
        }
        *measured = {.value = from_f88(answer.data), .state = ValueState::Valid};
    } else if (answer.type == MessageType::DataInvalid && measured != nullptr) {
        // The number becomes 0 in both cases, so everything inside the link goes on as in the original.
        *measured = {
            .value = 0.0F,
            .state = deviations.invalid_data_is_no_value ? ValueState::NoValue : ValueState::Valid,
        };
    }
}

bool is_ch_limit_answer(const Frame& answer) {
    return (answer.data_id == data_id::kChBounds && is_acknowledge(answer.type)) ||
           (answer.data_id == data_id::kMaxChSetpoint && answer.type == MessageType::ReadAck &&
            is_plausible_limit(high_byte(answer.data)));
}

}  // namespace ot3::link
