#include "ot3/update/reception.h"

#include <algorithm>

#include "ot3/elapsed.h"

namespace ot3::update {

namespace {

constexpr FileReport kNothingKnown;
/// With a slow connection a part of the file takes longer than the watchdog waits (30 s).
constexpr std::uint32_t kLongestWithoutPauseMs = 1000;

}  // namespace

/// Fills `file` from where it stopped before.
Reception::Result Reception::take(Connection& connection, std::span<std::uint8_t> file) {
    while (taken_ < file.size()) {
        const Arrival arrival = connection.receive(file.subspan(taken_));
        const std::uint32_t now_ms = pace_.now_ms();
        if (arrival.kind == Arrival::Kind::Closed) {
            return Result::Lost;
        }
        if (arrival.kind == Arrival::Kind::Bytes) {
            taken_ += std::min(arrival.bytes, file.size() - taken_);
            last_byte_ms_ = now_ms;
        }
        if (has_elapsed(now_ms, last_byte_ms_, kSilenceMs) || has_elapsed(now_ms, begin_ms_, kLongestMs)) {
            return Result::Timeout;
        }
        if (has_elapsed(now_ms, last_pause_ms_, kLongestWithoutPauseMs)) {
            pause();
        }
    }
    return Result::Good;
}

void Reception::pause() {
    pace_.give_way();
    last_pause_ms_ = pace_.now_ms();
}

/// The next part of the file. The first one tells whether the rest is worth taking.
Reception::Result Reception::take_part(Connection& connection, std::span<std::uint8_t> file,
                                       const Thermostat& thermostat) {
    const bool is_first = taken_ == 0;
    const std::span<std::uint8_t> until_here = file.first(std::min(file.size(), taken_ + kHeadBytes));
    const Result result = take(connection, until_here);
    if (result != Result::Good) {
        return result;
    }
    if (is_first) {
        check_head(until_here, file.size(), thermostat, report_);
        if (report_.fault != FileFault::None) {
            return Result::BadFile;
        }
        progress_.name(report_.facts.version.view());
    }
    progress_.note_transferred(taken_, file.size());
    pause();
    return Result::Good;
}

Reception::Result Reception::check(std::span<const std::uint8_t> file, const Thermostat& thermostat) {
    constexpr std::size_t kStepBytes = std::size_t{32} * 1024;
    check_.emplace(file, thermostat);
    while (!check_->advance(kStepBytes)) {
        pace_.give_way();
    }
    return check_->report().fault == FileFault::None ? Result::Good : Result::BadFile;
}

Reception::Result Reception::run(Connection& connection, std::span<std::uint8_t> memory, std::size_t file_bytes,
                                 const Thermostat& thermostat) {
    begin_ms_ = pace_.now_ms();
    last_byte_ms_ = begin_ms_;
    last_pause_ms_ = begin_ms_;
    taken_ = 0;
    check_.reset();
    report_ = kNothingKnown;
    if (file_bytes > std::min<std::size_t>(memory.size(), thermostat.slot_bytes)) {
        report_.fault = FileFault::Size;
        return Result::BadFile;
    }
    const std::span<std::uint8_t> file = memory.first(file_bytes);
    Result result = take_part(connection, file, thermostat);  // also of an empty file, which it refuses
    while (result == Result::Good && taken_ < file_bytes) {
        result = take_part(connection, file, thermostat);
    }
    return result == Result::Good ? check(file, thermostat) : result;
}

}  // namespace ot3::update
