#include "stm32.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <iterator>

#include "noise.h"

namespace ot3::sim {

namespace {

constexpr std::int64_t kTimeoutMs = 1000;
constexpr double kFastest = 0.8;  // the answer time varies by 20 % to both sides
constexpr double kVariation = 0.4;
constexpr std::int64_t kLongestAnswerMs = 990;
constexpr double kFlippedBit = 0.10;
constexpr double kNoAnswer = 0.05;
constexpr double kDamagedFrame = 0.02;
constexpr std::uint64_t kBits = 32;
constexpr std::int64_t kBitIndex = std::int64_t{1} << 50;
constexpr std::size_t kDamagedByte = 5;
constexpr std::uint16_t kLight = 300;

}  // namespace

void Stm32::reset() {
    reader_ = {};
    answers_.clear();
}

void Stm32::take(std::span<const std::uint8_t> bytes, std::int64_t now_ms, Boiler& boiler, const Knobs& knobs,
                 double outside_c) {
    for (const std::uint8_t byte : bytes) {
        const std::optional<UartFrame> frame = reader_.push(byte);
        if (frame && frame->id == frame_id::kOpenThermRequest && frame->payload.size() == sizeof(std::uint32_t)) {
            const std::uint32_t word =
                from_little_endian(std::span<const std::uint8_t>{frame->payload}.first<sizeof(std::uint32_t)>());
            words_.push_back(word);
            if (!knobs.is_on(Knob::Stm32Silent)) {
                forward(word, now_ms, boiler, knobs, outside_c);
            }
        }
    }
}

void Stm32::forward(std::uint32_t word, std::int64_t now_ms, Boiler& boiler, const Knobs& knobs, double outside_c) {
    const auto line = static_cast<LineFault>(knobs.number(Knob::Line));
    const Answer timeout{.due_ms = now_ms + kTimeoutMs, .word = 0, .status = answer_status::kTimeout};
    if (line == LineFault::Cut) {
        answers_.push_back(timeout);
        return;
    }
    const std::uint32_t reply = boiler.answer(word, now_ms, knobs, outside_c);
    if (line == LineFault::NoWayBack) {
        answers_.push_back(timeout);
        return;
    }
    const double factor = kFastest + kVariation * random_unit(seed_, Stream::AnswerTime, now_ms);
    const std::int64_t delay_ms =
        std::min(kLongestAnswerMs, std::int64_t{std::llround(knobs[Knob::AnswerMs] * factor)});
    const Answer answer{.due_ms = now_ms + delay_ms, .word = reply, .status = answer_status::kSuccess};
    answers_.push_back(line == LineFault::Noisy ? disturbed(answer, now_ms) : answer);
}

Stm32::Answer Stm32::disturbed(Answer answer, std::int64_t now_ms) const {
    const double chance = random_unit(seed_, Stream::LineNoise, now_ms);
    if (chance < kNoAnswer) {
        return {.due_ms = now_ms + kTimeoutMs, .word = 0, .status = answer_status::kTimeout};
    }
    if (chance < kNoAnswer + kFlippedBit) {
        answer.word ^= std::uint32_t{1} << (random_bits(seed_, Stream::LineNoise, kBitIndex + now_ms) % kBits);
        answer.status = answer_status::kInvalid;
        return answer;
    }
    answer.damaged = chance < kNoAnswer + kFlippedBit + kDamagedFrame;
    return answer;
}

std::uint32_t Stm32::deliver(std::int64_t now_ms, std::vector<std::uint8_t>& to_thermostat) {
    const auto due = std::ranges::find_if(answers_, [now_ms](const Answer& answer) { return answer.due_ms <= now_ms; });
    if (due == answers_.end()) {
        return 0;
    }
    const Answer answer = *due;
    answers_.erase(due);
    std::array<std::uint8_t, sizeof(std::uint32_t) + 1> payload{};
    std::ranges::copy(little_endian(answer.word), payload.begin());
    payload.back() = answer.status;
    std::vector<std::uint8_t> frame;
    append_frame(frame, frame_id::kOpenThermAnswer, payload);
    if (answer.damaged) {
        frame.erase(std::next(frame.begin(), kDamagedByte));
    }
    to_thermostat.insert(to_thermostat.end(), frame.begin(), frame.end());
    return answer.damaged ? 0 : answer.word;
}

void Stm32::report_sensor(std::vector<std::uint8_t>& to_thermostat, float temperature_c) const {
    std::vector<std::uint8_t> payload(sizeof(std::uint32_t), 0);  // boiler status, which nobody reads
    std::ranges::copy(little_endian(std::bit_cast<std::uint32_t>(temperature_c)), std::back_inserter(payload));
    payload.push_back(static_cast<std::uint8_t>(kLight & 0xFFU));
    payload.push_back(static_cast<std::uint8_t>(kLight >> 8U));
    append_frame(to_thermostat, frame_id::kSensors, payload);
}

}  // namespace ot3::sim
