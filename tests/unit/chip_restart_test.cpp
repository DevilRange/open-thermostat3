// F13: when the STM32 gets a pulse on its reset line. The numbers are from design decision 60.
#include "ot3/chip_restart.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "../ot_boiler_word.h"
#include "ot3/ot_data_id.h"
#include "ot3/stm_messages.h"

namespace ot3::link {
namespace {

using Reason = ChipRestart::Reason;
using Pulses = std::vector<std::uint64_t>;

constexpr std::uint32_t kSecondMs = 1000;
constexpr std::uint32_t kMinuteMs = 60 * kSecondMs;
constexpr std::uint32_t kHourMs = 60 * kMinuteMs;
constexpr std::uint64_t kDayMs = 24 * std::uint64_t{kHourMs};
constexpr ChipRestartSwitches kBoth{.if_silent = true, .if_boiler_not_heard = true};
constexpr ChipRestartSwitches kAsDelivered{.if_silent = true, .if_boiler_not_heard = false};

enum class Line : std::uint8_t {
    Works,
    BoilerSilent,  ///< the STM32 reports a time-out for every word
    ChipSilent,    ///< at most its own reports about light and temperature
};

/// The main loop with a link of the usual pace. `line` is what is at the other end of the wire.
struct Bench {
    explicit Bench(const ChipRestartSwitches& switches, std::uint32_t start = 0)
        : start_ms(start), rule(switches, start) {}

    [[nodiscard]] std::uint32_t now_ms() const { return start_ms + static_cast<std::uint32_t>(ran_ms); }

    void hear(const ReceivedFrame& frame) {
        if (const auto answer = decode_opentherm_answer(frame)) {
            rule.on_answer(*answer);
        }
    }
    void hear_boiler() {
        const std::uint32_t word = test::boiler_word(MessageType::ReadAck, data_id::kPressure, 0);
        rule.on_answer({.word = word, .status = answer_status::kSuccess});
    }
    void hear_time_out() { rule.on_answer({.word = 0, .status = answer_status::kTimeout}); }

    /// One pass. Gives the pulse if one is due.
    void pass(std::uint32_t step_ms, bool updating = false) {
        ran_ms += step_ms;
        due = rule.pass({.now_ms = now_ms(), .words_sent = words, .updating = updating});
        if (due.has_value()) {
            pulses.push_back(ran_ms);
            reasons.push_back(*due);
            rule.on_restarted();
        }
    }
    void run(std::uint64_t duration_ms, Line line, std::uint32_t step_ms = 500) {
        const std::uint64_t end_ms = ran_ms + duration_ms;
        const std::uint32_t pace_ms = line == Line::ChipSilent ? 2100 : line == Line::BoilerSilent ? 1500 : 500;
        while (ran_ms < end_ms) {
            if (ran_ms + step_ms >= next_word_ms) {
                next_word_ms = ran_ms + step_ms + pace_ms;
                ++words;
                if (line == Line::Works) {
                    hear_boiler();
                } else if (line == Line::BoilerSilent) {
                    hear_time_out();
                }
            }
            pass(step_ms);
        }
    }

    std::uint32_t start_ms;
    std::uint64_t ran_ms = 0;  ///< also the time in `pulses`
    std::uint64_t next_word_ms = 0;
    std::uint32_t words = 0;
    ChipRestart rule;
    std::optional<Reason> due;
    Pulses pulses;
    std::vector<Reason> reasons;
};

/// Times between the pulses.
Pulses gaps(const Pulses& pulses) {
    Pulses result;
    for (std::size_t i = 1; i < pulses.size(); ++i) {
        result.push_back(pulses[i] - pulses[i - 1]);
    }
    return result;
}

TEST_CASE("F13: with both switches off there is never a pulse, and nothing is shown") {
    for (const Line line : {Line::ChipSilent, Line::BoilerSilent}) {
        Bench bench({});
        bench.run(kDayMs, line);
        CHECK(bench.pulses.empty());
        CHECK_FALSE(bench.rule.chip_is_silent());
    }
}

TEST_CASE("F13: each switch acts on its own case only") {
    Bench silent({.if_silent = true});
    silent.run(kHourMs, Line::BoilerSilent);
    CHECK(silent.pulses.empty());
    silent.run(2 * kMinuteMs, Line::ChipSilent);
    CHECK(silent.reasons == std::vector{Reason::ChipSilent});

    Bench not_heard({.if_boiler_not_heard = true});
    not_heard.run(kHourMs, Line::ChipSilent);
    CHECK(not_heard.pulses.empty());
    CHECK_FALSE(not_heard.rule.chip_is_silent());
    not_heard.run(11 * kMinuteMs, Line::BoilerSilent);
    CHECK(not_heard.reasons == std::vector{Reason::BoilerNotHeard});
}

TEST_CASE("F13: a chip that is silent for 89 s is left alone, after 91 s it is restarted, also if it never spoke") {
    for (const std::uint32_t worked_ms : {0U, 10 * kMinuteMs}) {
        Bench bench(kBoth);
        bench.run(worked_ms, Line::Works);
        bench.run(89 * kSecondMs, Line::ChipSilent);
        CHECK(bench.pulses.empty());
        CHECK_FALSE(bench.rule.chip_is_silent());
        bench.run(2 * kSecondMs, Line::ChipSilent);
        CHECK(bench.reasons == std::vector{Reason::ChipSilent});
        CHECK(bench.rule.chip_is_silent());
        CHECK(bench.rule.restarts_in_a_row() == 1);
        bench.run(3 * kSecondMs, Line::BoilerSilent);
        CHECK_FALSE(bench.rule.chip_is_silent());
    }
}

TEST_CASE("F13: what the chip sends on its own is no sign that its OpenTherm part works") {
    constexpr std::uint8_t kSensorReport = 3;
    constexpr std::array<std::uint8_t, 5> kPayload{};  // as long as that of an answer
    Bench bench(kBoth);
    for (int i = 0; i < 20; ++i) {
        bench.hear({.id = kSensorReport, .payload = kPayload});
        bench.run(5 * kSecondMs, Line::ChipSilent);
    }
    CHECK(bench.reasons == std::vector{Reason::ChipSilent});
}

TEST_CASE("F13: silence counts only if at least 20 words went out in that time, also when their number wraps") {
    for (const std::uint32_t words_before : {0U, 0xFFFF'FFF5U}) {
        Bench bench(kBoth);
        bench.words = words_before;
        bench.hear_boiler();
        bench.pass(500);
        bench.words += 19;
        for (int i = 0; i < 1000; ++i) {
            bench.pass(500);
        }
        CHECK(bench.pulses.empty());
        ++bench.words;
        bench.pass(500);
        CHECK(bench.pulses.size() == 1);
    }
}

TEST_CASE("F13: a boiler that is not heard for 10 minutes leads to a pulse, one answer starts the time again") {
    Bench bench(kBoth);
    bench.run(kMinuteMs, Line::Works);
    bench.run(10 * kMinuteMs - 5 * kSecondMs, Line::BoilerSilent);
    bench.hear_boiler();
    bench.run(10 * kMinuteMs - 5 * kSecondMs, Line::BoilerSilent);
    CHECK(bench.pulses.empty());
    bench.run(10 * kSecondMs, Line::BoilerSilent);
    CHECK(bench.reasons == std::vector{Reason::BoilerNotHeard});
    CHECK_FALSE(bench.rule.chip_is_silent());
}

TEST_CASE("F13: while our own sending stands still the silence is ours") {
    const auto stand_still = [](Bench& bench) {
        for (std::uint32_t i = 0; i < 2 * kHourMs / 500; ++i) {
            bench.pass(500);
        }
    };
    Bench bench(kBoth);
    bench.run(9 * kMinuteMs, Line::BoilerSilent);
    stand_still(bench);
    CHECK(bench.pulses.empty());
    bench.run(50 * kSecondMs, Line::BoilerSilent);
    CHECK(bench.pulses.empty());  // the two hours do not count for the boiler either
    bench.run(10 * kSecondMs, Line::BoilerSilent);
    CHECK(bench.pulses.size() == 1);
    stand_still(bench);  // the next pulse would be due by now
    CHECK(bench.pulses.size() == 1);
}

TEST_CASE(
    "F13: for a month, a silent chip every 10 minutes; a silent boiler after 10 and 20 minutes, then every hour") {
    for (const Line line : {Line::ChipSilent, Line::BoilerSilent}) {
        Bench bench(kBoth);
        bench.run(30 * kDayMs, line);
        const Pulses between = gaps(bench.pulses);
        REQUIRE(between.size() > 700);
        CHECK(bench.rule.restarts_in_a_row() == bench.pulses.size());
        CHECK(bench.rule.restarts_since_start() == bench.pulses.size());
        for (std::size_t i = 0; i < between.size(); ++i) {
            const std::uint64_t wanted_ms = i < 2 || line == Line::ChipSilent ? 10 * kMinuteMs : kHourMs;
            CHECK(between[i] >= wanted_ms);
            CHECK(between[i] <= wanted_ms + 2 * kSecondMs);
        }
    }
}

TEST_CASE("F13: one count for both reasons, but only the boiler that is not heard waits for an hour") {
    Bench both(kBoth);
    both.run(2 * kMinuteMs, Line::ChipSilent);
    both.run(12 * kMinuteMs, Line::BoilerSilent);
    CHECK(both.reasons == std::vector{Reason::ChipSilent, Reason::BoilerNotHeard});
    both.run(7 * kMinuteMs, Line::ChipSilent);
    CHECK(both.pulses.size() == 2);
    both.run(2 * kMinuteMs, Line::ChipSilent);
    CHECK(both.pulses.size() == 3);
    both.run(55 * kMinuteMs, Line::BoilerSilent);
    CHECK(both.pulses.size() == 3);
    both.run(2 * kMinuteMs, Line::ChipSilent);  // less than an hour after the last one
    CHECK(both.pulses.size() == 4);
    CHECK(both.reasons.back() == Reason::ChipSilent);
}

TEST_CASE("F13: a boiler that is heard for a minute after each pulse does not get more pulses") {
    Bench bench(kBoth);
    for (std::uint64_t pulses = 0; bench.ran_ms < 7 * kDayMs;) {
        bench.run(kSecondMs, Line::BoilerSilent);
        if (bench.pulses.size() > pulses) {
            pulses = bench.pulses.size();
            bench.run(kMinuteMs, Line::Works);
        }
    }
    CHECK(bench.pulses.size() > 7 * 23);
    CHECK(bench.pulses.size() <= 3 + 7 * 24);
    CHECK(bench.rule.restarts_in_a_row() == bench.pulses.size());
}

TEST_CASE("F13: a chip that hangs again and again is silent for as short as the 10 minutes between two pulses allow") {
    struct Case {
        std::uint32_t works_min;  // after each start
        double most_silent_percent;
    };
    for (const Case& tried : {Case{2, 81.0}, Case{30, 5.0}, Case{60, 2.6}}) {
        CAPTURE(tried.works_min);
        Bench bench(kAsDelivered);
        bench.run(tried.works_min * kMinuteMs, Line::Works);
        std::uint64_t silent_ms = 0;
        while (bench.ran_ms < 30 * kDayMs) {
            const std::uint64_t since_ms = bench.ran_ms;
            for (const std::size_t pulses = bench.pulses.size(); bench.pulses.size() == pulses;) {
                bench.run(kSecondMs, Line::ChipSilent);
            }
            silent_ms += bench.ran_ms - since_ms;
            bench.run(tried.works_min * kMinuteMs, Line::Works);
        }
        CHECK(static_cast<double>(silent_ms) * 100.0 / static_cast<double>(bench.ran_ms) < tried.most_silent_percent);
        for (const std::uint64_t gap_ms : gaps(bench.pulses)) {
            CHECK(gap_ms >= 10 * kMinuteMs);
            CHECK(gap_ms <= std::max(10U, tried.works_min + 2U) * kMinuteMs + 2 * kSecondMs);
        }
    }
}

TEST_CASE("F13: as delivered, no pulse in 60 days with a healthy chip, nor in a month with a boiler that is off") {
    for (const Line line : {Line::Works, Line::BoilerSilent}) {
        Bench bench(kAsDelivered, 0xFFFF'0000);
        bench.run((line == Line::Works ? 60 : 30) * kDayMs, line);
        CHECK(bench.pulses.empty());
        CHECK_FALSE(bench.rule.chip_is_silent());
    }
}

TEST_CASE("F13: after an hour that works the count starts again, whichever pulse has helped") {
    for (const std::size_t needed : {1U, 2U, 3U, 5U}) {
        CAPTURE(needed);
        Bench bench(kBoth);
        while (bench.pulses.size() < needed) {
            bench.run(kSecondMs, Line::ChipSilent);
        }
        bench.run(59 * kMinuteMs, Line::Works);
        CHECK(bench.rule.restarts_in_a_row() == needed);
        bench.run(2 * kMinuteMs, Line::Works);
        CHECK(bench.rule.restarts_in_a_row() == 0);
        CHECK(bench.rule.restarts_since_start() == needed);
        bench.run(91 * kSecondMs, Line::ChipSilent);
        CHECK(bench.pulses.size() == needed + 1);
    }
}

TEST_CASE("F13: no pulse during an update, and afterwards the time starts again") {
    for (const Line line : {Line::ChipSilent, Line::BoilerSilent}) {
        Bench bench(kBoth);
        const std::uint32_t limit_ms = line == Line::ChipSilent ? 90 * kSecondMs : 10 * kMinuteMs;
        bench.run(limit_ms - 5 * kSecondMs, line);
        for (int i = 0; i < 1200; ++i) {
            ++bench.words;
            if (line == Line::BoilerSilent) {
                bench.hear_time_out();
            }
            bench.pass(500, true);
            CHECK_FALSE(bench.rule.chip_is_silent());
        }
        bench.run(limit_ms - 5 * kSecondMs, line);
        CHECK(bench.pulses.empty());
        bench.run(10 * kSecondMs, line);
        CHECK(bench.pulses.size() == 1);
    }
}

TEST_CASE("F13: a main loop that was blocked has not listened, so that time does not count") {
    Bench bench(kBoth);
    bench.run(kMinuteMs, Line::Works);
    for (int i = 0; i < 20; ++i) {
        bench.words += 60;  // the other task goes on
        bench.pass(2 * kMinuteMs);
        CHECK(bench.pulses.empty());
    }
    bench.hear_boiler();  // it has waited in the buffer
    bench.pass(2 * kMinuteMs);
    bench.run(89 * kSecondMs, Line::ChipSilent);
    CHECK(bench.pulses.empty());
}

TEST_CASE("F13: a pulse that could not be given stays due") {
    ChipRestart rule(kBoth, 0);
    std::uint32_t now_ms = 0;
    const auto pass = [&] {
        now_ms += kSecondMs;
        return rule.pass({.now_ms = now_ms, .words_sent = now_ms / 2000, .updating = false});
    };
    while (!pass().has_value()) {
        REQUIRE(now_ms < 2 * kMinuteMs);
    }
    CHECK(rule.restarts_since_start() == 0);
    CHECK(pass() == Reason::ChipSilent);
    rule.on_restarted();
    CHECK(rule.restarts_since_start() == 1);
    CHECK_FALSE(pass().has_value());
}

TEST_CASE("F13: 60 days with a boiler that answers bring no pulse, and a later loss is seen as fast as the first") {
    Bench bench(kBoth, 0xFFFF'0000);
    bench.run(2 * kMinuteMs, Line::ChipSilent, kSecondMs);  // over the wrap of the counter
    CHECK(bench.pulses.size() == 1);
    bench.run(60 * kDayMs, Line::Works, kSecondMs);  // over the next one
    CHECK(bench.pulses.size() == 1);
    bench.run(89 * kSecondMs, Line::ChipSilent);
    CHECK(bench.pulses.size() == 1);
    bench.run(2 * kSecondMs, Line::ChipSilent);
    CHECK(bench.pulses.size() == 2);
}

TEST_CASE("F13: 60 days with a silent boiler bring one pulse an hour, also over the wrap of the counter") {
    Bench bench(kBoth, 0xFFFF'0000);
    bench.run(60 * kDayMs, Line::BoilerSilent, kSecondMs);
    const Pulses between = gaps(bench.pulses);
    REQUIRE(between.size() > 1400);
    for (std::size_t i = 2; i < between.size(); ++i) {
        CHECK(between[i] >= kHourMs);
        CHECK(between[i] <= kHourMs + 2 * kSecondMs);
    }
}

}  // namespace
}  // namespace ot3::link
