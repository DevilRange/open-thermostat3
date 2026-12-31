#include "ot3/ot_exhaust.h"

#include <cmath>
#include <limits>

#include "ot3/elapsed.h"
#include "ot3/ot_data_id.h"

namespace ot3::link {

namespace {

/// After this time the exhaust is not colder than 2 degrees any more, whatever the weather.
constexpr std::uint32_t kLongBurnMs = 120'000;

struct Range {
    std::int16_t lowest;
    std::int16_t highest;
};

constexpr bool is_within(const Range& range, std::int16_t number) {
    return number >= range.lowest && number <= range.highest;
}

/// What the standard allows, in whole degrees.
constexpr Range kStandard = {.lowest = -40, .highest = 500};
/// Numbers that only the other format can mean: -40 to -0.16 and 1.96 to 125 degrees.
constexpr Range kFractionBelowZero = {.lowest = -10'240, .highest = -41};
constexpr Range kFractionAboveZero = {.lowest = 501, .highest = 32'000};
/// In the other format 0.08 to 1.95 degrees, which no exhaust has after a long burn.
constexpr Range kStandardWhileBurning = {.lowest = 20, .highest = 500};
/// What is told in the other format: from -40 degrees up, without 0x7FFF, which stands for "no sensor" like 0x8000.
constexpr Range kFraction = {.lowest = -10'240, .highest = std::numeric_limits<std::int16_t>::max() - 1};

ExhaustFormat proven_by(std::int16_t number, bool has_burnt_long) {
    if (is_within(kFractionBelowZero, number) || is_within(kFractionAboveZero, number)) {
        return ExhaustFormat::Fraction;
    }
    if (has_burnt_long && is_within(kStandardWhileBurning, number)) {
        return ExhaustFormat::Standard;
    }
    return ExhaustFormat::Unknown;
}

}  // namespace

void ExhaustFormatFinder::enable(bool on, BoilerModel& boiler) {
    const bool was_on = boiler.exhaust_format != ExhaustFormat::AsSent;
    if (on != was_on) {
        boiler.exhaust_format = on ? ExhaustFormat::Unknown : ExhaustFormat::AsSent;
        boiler.exhaust_needs_switch = false;
        last_proof_ = ExhaustFormat::Unknown;
    }
}

void ExhaustFormatFinder::on_answer(std::uint32_t now_ms, const Frame& answer, bool was_lost, BoilerModel& boiler) {
    if (was_lost) {
        follow_flame(now_ms, false);  // nobody knows whether it went out meanwhile
    }
    if (answer.data_id == data_id::kStatus && is_acknowledge(answer.type)) {
        follow_flame(now_ms, boiler.flame);
    } else if (answer.data_id == data_id::kExhaustTemperature) {
        if (is_acknowledge(answer.type)) {
            boiler.exhaust_is_known = true;
            judge(now_ms, boiler);
        } else if (answer.type == MessageType::DataInvalid) {
            boiler.exhaust_is_known = false;
            boiler.exhaust_needs_switch = false;
        }
    }
}

void ExhaustFormatFinder::follow_flame(std::uint32_t now_ms, bool is_burning) {
    if (!is_burning) {
        burning_since_ms_.reset();
        has_burnt_long_ = false;
    } else if (!burning_since_ms_.has_value()) {
        burning_since_ms_ = now_ms;
    } else {
        has_burnt_long_ = has_burnt_long_ || has_elapsed(now_ms, *burning_since_ms_, kLongBurnMs);
    }
}

/// Only numbers above 500: below zero a boiler without a sensor may send anything. Two in a row, as for a proof.
void ExhaustFormatFinder::look_for_other_format(BoilerModel& boiler) {
    const ExhaustFormat proof =
        is_within(kFractionAboveZero, boiler.exhaust_c) ? ExhaustFormat::Fraction : ExhaustFormat::Unknown;
    boiler.exhaust_needs_switch = proof == ExhaustFormat::Fraction && proof == last_proof_;
    last_proof_ = proof;
}

/// A format needs two proofs without one of the opposite in between. It stays until the opposite has two.
void ExhaustFormatFinder::judge(std::uint32_t now_ms, BoilerModel& boiler) {
    if (boiler.exhaust_format == ExhaustFormat::AsSent) {
        look_for_other_format(boiler);
        return;
    }
    follow_flame(now_ms, burning_since_ms_.has_value());
    const ExhaustFormat proof = proven_by(boiler.exhaust_c, has_burnt_long_);
    if (proof == ExhaustFormat::Unknown) {
        return;
    }
    if (proof == last_proof_) {
        boiler.exhaust_format = proof;
    }
    last_proof_ = proof;
}

std::optional<std::int16_t> told_exhaust_c(const BoilerModel& boiler, bool is_lost) {
    if (!boiler.exhaust_is_known) {
        return std::nullopt;
    }
    if (boiler.exhaust_format == ExhaustFormat::AsSent) {
        return boiler.exhaust_c;
    }
    if (is_lost) {
        return std::nullopt;
    }
    if (boiler.exhaust_format == ExhaustFormat::Standard && is_within(kStandard, boiler.exhaust_c)) {
        return boiler.exhaust_c;
    }
    if (boiler.exhaust_format == ExhaustFormat::Fraction && is_within(kFraction, boiler.exhaust_c)) {
        return static_cast<std::int16_t>(std::lround(from_f88(static_cast<std::uint16_t>(boiler.exhaust_c))));
    }
    return std::nullopt;
}

}  // namespace ot3::link
