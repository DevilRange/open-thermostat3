// The OpenTherm side of the boiler. The data IDs and their formats: docs/research/opentherm.md.
#include <algorithm>
#include <cmath>

#include "boiler.h"

namespace ot3::sim {

namespace {

constexpr std::uint8_t kFaultBit = 0x01;
constexpr std::uint8_t kHeatingBit = 0x02;
constexpr std::uint8_t kHotWaterBit = 0x04;
constexpr std::uint8_t kFlameBit = 0x08;
constexpr std::uint8_t kHeatingRequestBit = 0x01;
constexpr std::uint8_t kHotWaterRequestBit = 0x02;

constexpr std::uint8_t kHotWaterPresent = 0x01;
constexpr std::uint8_t kHasTank = 0x08;
constexpr std::uint8_t kMemberId = 11;
constexpr std::uint8_t kCapacityKw = 24;
constexpr std::uint8_t kBothSettingsWritable = 0x03;
constexpr std::uint8_t kGasFault = 0x08;
constexpr double kPressureBar = 1.5;
constexpr double kPercent = 100.0;
constexpr std::uint8_t kVersionId = 125;
constexpr std::uint8_t kProductId = 127;

/// What the knob `boiler_outside` stands for.
enum class OutsideAnswer : std::uint8_t { Sensor, AlwaysZero, DataInvalid, UnknownId };

std::uint8_t whole(double value) {
    return static_cast<std::uint8_t>(std::lround(value));
}

}  // namespace

std::uint8_t Boiler::status_bits(const Knobs& knobs) const {
    std::uint8_t bits = 0;
    bits |= knobs.is_on(Knob::BoilerFault) ? kFaultBit : std::uint8_t{0};
    bits |= heating_active_ ? kHeatingBit : std::uint8_t{0};
    bits |= making_hot_water_ ? kHotWaterBit : std::uint8_t{0};
    bits |= flame() ? kFlameBit : std::uint8_t{0};
    return bits;
}

std::uint32_t Boiler::answer(std::uint32_t request, std::int64_t now_ms, const Knobs& knobs, double outside_c) {
    const Word word = unpack(request);
    if (word.id == data_id::kStatus) {
        heating_requested_ = (word.high() & kHeatingRequestBit) != 0;
        hot_water_requested_ = (word.high() & kHotWaterRequestBit) != 0;
        last_status_ms_ = now_ms;
        return pack({.type = WordType::ReadAck, .id = word.id, .data = bytes(word.high(), status_bits(knobs))});
    }
    return pack(reply(word, knobs, outside_c));
}

Word Boiler::reply(const Word& request, const Knobs& knobs, double outside_c) {
    const Word unknown{.type = WordType::UnknownDataId, .id = request.id, .data = 0};
    if (request.type == WordType::WriteData) {
        const bool accepted = accept_write(request, knobs);
        return accepted ? Word{.type = WordType::WriteAck, .id = request.id, .data = request.data} : unknown;
    }
    if (request.id == data_id::kOutsideTemperature && !knobs.is_on(Knob::BoilerSimple)) {
        return outside_reply(knobs, outside_c);
    }
    const std::optional<std::uint16_t> data = read(request.id, knobs);
    return data ? Word{.type = WordType::ReadAck, .id = request.id, .data = *data} : unknown;
}

Word Boiler::outside_reply(const Knobs& knobs, double outside_c) {
    Word word{.type = WordType::ReadAck, .id = data_id::kOutsideTemperature, .data = 0};
    switch (static_cast<OutsideAnswer>(knobs.number(Knob::BoilerOutside))) {
        case OutsideAnswer::Sensor:
            word.data = f88(outside_c);
            break;
        case OutsideAnswer::AlwaysZero:
            break;
        case OutsideAnswer::DataInvalid:
            word.type = WordType::DataInvalid;
            break;
        case OutsideAnswer::UnknownId:
            word.type = WordType::UnknownDataId;
            break;
    }
    return word;
}

bool Boiler::accept_write(const Word& request, const Knobs& knobs) {
    switch (request.id) {
        case data_id::kFlowSetpoint:
            requested_flow_c_ = from_f88(request.data);
            return true;
        case data_id::kMaxModulation:
            max_modulation_ = std::min(1.0, from_f88(request.data) / kPercent);
            return true;
        case data_id::kHotWaterSetpoint:
            hot_water_setpoint_c_ = from_f88(request.data);
            return !knobs.is_on(Knob::BoilerSimple);
        case data_id::kMaxFlowSetpoint:
            if (!knobs.is_on(Knob::BoilerSimple)) {
                max_setpoint_c_ = std::min(from_f88(request.data), knob_max_c_);
            }
            return !knobs.is_on(Knob::BoilerSimple);
        default:  // room temperatures, versions: only taken notice of
            return !knobs.is_on(Knob::BoilerSimple);
    }
}

std::optional<std::uint16_t> Boiler::read(std::uint8_t id, const Knobs& knobs) const {
    switch (id) {  // these every boiler must know
        case data_id::kBoilerConfig:
            return bytes(knobs.is_on(Knob::BoilerTank) ? kHotWaterPresent | kHasTank : kHotWaterPresent, kMemberId);
        case data_id::kModulation:
            return f88(kPercent * power_w_ / kHighestPowerW);
        case data_id::kFlowTemperature:
            return f88(flow_c());
        default:
            return knobs.is_on(Knob::BoilerSimple) ? std::nullopt : read_optional(id, knobs);
    }
}

std::optional<std::uint16_t> Boiler::read_optional(std::uint8_t id, const Knobs& knobs) const {
    switch (id) {
        case data_id::kFaults:
            return bytes(knobs.is_on(Knob::BoilerFault) ? kGasFault : std::uint8_t{0}, 0);
        case data_id::kRemoteParameters:
            return bytes(kBothSettingsWritable, kBothSettingsWritable);
        case data_id::kCapacity:
            return bytes(kCapacityKw, whole(kPercent * lowest_power_w_ / kHighestPowerW));
        case data_id::kPressure:
            return f88(kPressureBar);
        case data_id::kHotWaterTemperature:
            return f88(making_hot_water_ ? hot_water_setpoint_c_ : water_c_);
        case data_id::kReturnTemperature:
            return f88(return_c());
        case data_id::kHotWaterBounds:
            return bytes(whole(knobs[Knob::BoilerHotHighestC]), whole(knobs[Knob::BoilerHotLowestC]));
        case data_id::kFlowBounds:
            return bytes(whole(upper_bound_c_), whole(lowest_setpoint_c_));
        case data_id::kHotWaterSetpoint:
            return f88(hot_water_setpoint_c_);
        case data_id::kMaxFlowSetpoint:
            return f88(max_setpoint_c_);
        case data_id::kBurnerStarts:
            return static_cast<std::uint16_t>(burner_starts_);
        case data_id::kBurnerHours:
            return static_cast<std::uint16_t>(burner_hours());
        case kVersionId:
        case kProductId:
            return bytes(2, 2);
        default:
            return std::nullopt;
    }
}

}  // namespace ot3::sim
