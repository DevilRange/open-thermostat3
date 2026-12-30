#include "ot3/update/progress.h"

#include <algorithm>
#include <array>

#include "ot3/elapsed.h"

namespace ot3::update {

namespace {

[[nodiscard]] std::uint32_t share(std::size_t part, std::size_t whole, std::uint32_t most) {
    return whole == 0 ? most : static_cast<std::uint32_t>(std::min(part, whole) * most / whole);
}

// Functions marked noinline keep their stack frames apart, so that they do not add up in one.

/// There is room for the longest answer: "fail:0:", a version of 32 characters, ':' and a code of 7.
[[gnu::noinline]] void add(Progress::Text& text, std::string_view addition) {
    (void)text.append(addition);
}

[[gnu::noinline]] void add_percent(Progress::Text& text, std::uint32_t percent) {
    constexpr std::uint32_t kTen = 10;
    const std::array<char, 2> digits = {
        static_cast<char>('0' + (percent / kTen)),
        static_cast<char>('0' + (percent % kTen)),
    };
    add(text, std::string_view(digits.data(), digits.size()).substr(percent < kTen ? 1 : 0));
}

}  // namespace

void Progress::begin() {
    *this = {};
    phase_ = Phase::Running;
}

void Progress::name(std::string_view version) {
    version_ = {};
    for (const char character : version) {
        const char shown = character == ':' ? '-' : character;
        (void)version_.append({&shown, 1});
    }
}

void Progress::note_transferred(std::size_t part, std::size_t whole) {
    percent_ = share(part, whole, kTransferred);
}

void Progress::note_written(std::size_t part, std::size_t whole) {
    percent_ = kTransferred + share(part, whole, kMostWriting - kTransferred);
}

void Progress::finish() {
    phase_ = Phase::Done;
}

void Progress::fail(std::string_view code, std::uint32_t now_ms) {
    phase_ = Phase::Failed;
    code_ = code;
    failed_ms_ = now_ms;
}

void Progress::tick(std::uint32_t now_ms) {
    if (phase_ == Phase::Failed && stamp_age_ms(now_ms, failed_ms_) >= kFailureShownMs) {
        *this = {};
    }
}

void Progress::put_text(Text& text) const {
    text = {};
    switch (phase_) {
        case Phase::Idle:
            add(text, "idle:");
            return;
        case Phase::Running:
            add(text, "run:");
            add_percent(text, percent_);
            add(text, ":");
            break;
        case Phase::Done:
            add(text, "done:100:");
            break;
        case Phase::Failed:
            add(text, "fail:0:");
            break;
    }
    add(text, version_.view());
    if (phase_ == Phase::Failed) {
        add(text, ":");
        add(text, code_);
    }
}

}  // namespace ot3::update
