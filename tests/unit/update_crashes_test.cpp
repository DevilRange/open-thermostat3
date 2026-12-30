// Counting crashes, and the reduced start (F08, section 5, point 9, and design decision 68).

#include <doctest/doctest.h>

#include <random>

#include "ot3/update/early_crashes.h"

namespace {

using namespace ot3::update;

constexpr std::uint32_t kMinuteMs = 60'000;
constexpr std::uint32_t kHourMs = 60 * kMinuteMs;

/// The memory of one unit, over its restarts.
struct Memory {
    EarlyCrashes::Memory words{};
    ReducedStart rules;
    Digest build{1, 2, 3, 4};

    EarlyCrashes counter() { return EarlyCrashes(words); }
    /// Returns whether the start is reduced.
    bool start(bool is_crash, bool is_on_trial = false) {
        EarlyCrashes crashes = counter();
        last_count = crashes.note_start(is_crash, build);
        crashes.decide(is_on_trial, rules);
        return crashes.is_reduced();
    }
    bool crash() { return start(true); }
    /// The restart that ends a reduced start.
    bool try_all() {
        counter().note_try();
        return start(false);
    }
    std::uint32_t wait_ms() { return counter().wait_ms(rules); }
    bool leaves_out_network() { return counter().leaves_out_network(); }
    /// A reduced start that runs for so long.
    void wait(int minutes) {
        for (int minute = 1; minute <= minutes; ++minute) {
            counter().note_waited_minute();
            if (minute == 10) {
                counter().note_long_run();
            }
        }
    }

    std::uint32_t last_count = 0;
};

Memory after_five_crashes() {
    Memory memory;
    CHECK_FALSE(memory.start(false));
    for (std::uint32_t i = 1; i < EarlyCrashes::kTooMany; ++i) {
        CHECK_FALSE(memory.crash());
        CHECK(memory.last_count == i);
    }
    CHECK(memory.crash());
    CHECK(memory.last_count == EarlyCrashes::kTooMany);  // so that VersionGuard is asked, this once
    return memory;
}

TEST_CASE("crashes: five in a row, each soon after its start") {
    Memory memory;
    memory.rules.is_allowed = false;
    for (const std::uint32_t content : {0x00000000U, 0xFFFFFFFFU, 0x5A5A5A5AU}) {
        memory.words.fill(content);
        CHECK_FALSE(memory.crash());
        CHECK(memory.last_count == 0);  // the first start with power is no crash of ours
        for (std::uint32_t i = 1; i <= EarlyCrashes::kTooMany + 2; ++i) {
            CHECK_FALSE(memory.crash());  // switched off: as before
            CHECK(memory.last_count == i);
        }
        CHECK_FALSE(memory.start(false));  // a wanted restart
        CHECK(memory.last_count == 0);
        CHECK_FALSE(memory.crash());
        CHECK(memory.last_count == 1);
    }
}

TEST_CASE("crashes: one after a long run does not count, and ends the row") {
    Memory memory;
    (void)memory.start(false);
    (void)memory.crash();
    (void)memory.crash();
    CHECK(memory.last_count == 2);
    memory.counter().note_long_run();
    (void)memory.crash();
    CHECK(memory.last_count == 0);
    (void)memory.crash();
    CHECK(memory.last_count == 1);
}

TEST_CASE("crashes: every changed bit in the memory is noticed, also in a reduced start") {
    const Memory reduced = after_five_crashes();
    for (std::size_t bit = 0; bit < sizeof(EarlyCrashes::Memory) * 8; ++bit) {
        Memory memory = reduced;
        memory.words.at(bit / 32) ^= 1U << (bit % 32);
        CHECK_FALSE(memory.crash());
        CHECK(memory.last_count == 0);
    }
}

TEST_CASE("crashes: no random content makes a start reduced") {
    std::mt19937 chance(68);
    for (int i = 0; i < 100'000; ++i) {
        Memory memory;
        for (std::uint32_t& word : memory.words) {
            word = static_cast<std::uint32_t>(chance());
        }
        REQUIRE_FALSE(memory.start(i % 2 == 0));
        REQUIRE(memory.last_count == 0);
    }
}

TEST_CASE(
    "reduced start: after the fifth early crash, again after every further crash, and VersionGuard is not asked "
    "again") {
    Memory memory = after_five_crashes();
    CHECK(memory.wait_ms() == kHourMs);
    for (int i = 0; i < 20; ++i) {
        CHECK(memory.crash());
        CHECK(memory.last_count == 0);
        CHECK(memory.wait_ms() == kHourMs);
    }
    memory.counter().note_long_run();  // ten minutes without the parts that are left out prove nothing
    CHECK(memory.crash());
}

TEST_CASE("reduced start: everything is tried after an hour, then every six hours") {
    Memory memory = after_five_crashes();
    for (int i = 0; i < 3; ++i) {
        CHECK_FALSE(memory.try_all());
        CHECK(memory.last_count == 0);
        CHECK(memory.crash());  // at once: the try has failed
        CHECK(memory.last_count == 0);
        CHECK(memory.wait_ms() == 6 * kHourMs);
    }
    CHECK_FALSE(memory.try_all());
    memory.counter().note_long_run();
    for (std::uint32_t i = 0; i < EarlyCrashes::kTooMany; ++i) {
        CHECK_FALSE(memory.crash());  // everything was forgotten, so this is a new row
        CHECK(memory.last_count == i);
    }
    CHECK(memory.crash());
    CHECK(memory.wait_ms() == kHourMs);
}

TEST_CASE(
    "second step: after an early crash of a reduced start; a later crash repeats the step, and there is no third") {
    Memory memory = after_five_crashes();
    CHECK_FALSE(memory.leaves_out_network());
    memory.wait(11);
    for (int i = 0; i < 3; ++i) {
        CHECK(memory.crash());
        CHECK_FALSE(memory.leaves_out_network());
        memory.wait(11);
    }
    CHECK(memory.crash());
    CHECK_FALSE(memory.leaves_out_network());
    for (int i = 0; i < 20; ++i) {
        CHECK(memory.crash());  // at once
        CHECK(memory.leaves_out_network());
        CHECK(memory.last_count == 0);
    }
    memory.wait(11);
    CHECK(memory.crash());
    CHECK(memory.leaves_out_network());
}

TEST_CASE("second step: a failed try goes straight back to the step that worked, a good one forgets everything") {
    for (const bool is_second : {false, true}) {
        CAPTURE(is_second);
        Memory memory = after_five_crashes();
        if (is_second) {
            CHECK(memory.crash());
        }
        for (int i = 0; i < 3; ++i) {
            memory.wait(20);
            CHECK_FALSE(memory.try_all());
            CHECK_FALSE(memory.leaves_out_network());  // everything is tried, the network too
            CHECK(memory.crash());
            CHECK(memory.leaves_out_network() == is_second);
            CHECK(memory.last_count == 0);
            CHECK(memory.wait_ms() == 6 * kHourMs);
        }
        CHECK_FALSE(memory.try_all());
        memory.counter().note_long_run();
        for (std::uint32_t i = 0; i < EarlyCrashes::kTooMany; ++i) {
            CHECK_FALSE(memory.crash());
        }
        CHECK(memory.crash());
        CHECK_FALSE(memory.leaves_out_network());
        CHECK(memory.wait_ms() == kHourMs);
    }
}

TEST_CASE("reduced start: a crash does not begin the wait anew, in both steps and in both waits") {
    for (const bool is_second : {false, true}) {
        CAPTURE(is_second);
        Memory memory = after_five_crashes();
        if (is_second) {
            CHECK(memory.crash());
        }
        CHECK(memory.wait_ms() == kHourMs);
        memory.wait(50);
        CHECK(memory.crash());
        CHECK(memory.wait_ms() == 10 * kMinuteMs);
        memory.wait(10);
        CHECK(memory.wait_ms() == 0);
        memory.wait(10);  // something keeps the restart back
        CHECK(memory.wait_ms() == 0);
        CHECK(memory.crash());  // before the restart
        CHECK(memory.wait_ms() == 0);
        CHECK_FALSE(memory.try_all());
        CHECK(memory.crash());
        for (int i = 0; i < 7; ++i) {
            CHECK(memory.wait_ms() == 6 * kHourMs - (static_cast<std::uint32_t>(i) * 50 * kMinuteMs));
            memory.wait(50);
            CHECK(memory.crash());
        }
        CHECK(memory.wait_ms() == 10 * kMinuteMs);
        CHECK(memory.leaves_out_network() == is_second);
    }
}

TEST_CASE("reduced start: a crash in the restart that begins a try is a failed try, in both steps") {
    for (const bool is_second : {false, true}) {
        CAPTURE(is_second);
        Memory memory = after_five_crashes();
        if (is_second) {
            CHECK(memory.crash());
        }
        memory.wait(60);
        CHECK(memory.wait_ms() == 0);
        memory.counter().note_try();
        CHECK(memory.crash());
        CHECK(memory.leaves_out_network() == is_second);
        CHECK(memory.wait_ms() == 6 * kHourMs);  // not 0, or the next start would restart at once and crash there again
        CHECK_FALSE(memory.start(false));        // the mark is gone: a wanted restart
        for (std::uint32_t i = 1; i < EarlyCrashes::kTooMany; ++i) {
            CHECK_FALSE(memory.crash());
        }
    }
}

TEST_CASE("reduced start: a wanted restart, a power cut and another version start with everything") {
    Memory memory = after_five_crashes();
    CHECK_FALSE(memory.start(false));
    CHECK_FALSE(memory.crash());
    CHECK(memory.last_count == 1);

    memory = after_five_crashes();
    memory.words.fill(0x5A5A5A5A);
    CHECK_FALSE(memory.start(false));

    memory = after_five_crashes();
    memory.build = {5, 6, 7, 8};
    CHECK_FALSE(memory.crash());  // the bootloader went back after a crash
    CHECK(memory.last_count == 0);
}

TEST_CASE("reduced start: five wanted restarts in a row are no crashes") {
    Memory memory;
    for (int i = 0; i < 12; ++i) {
        CHECK_FALSE(memory.start(false));
        CHECK(memory.last_count == 0);
    }
}

TEST_CASE("reduced start: never while a version is on trial") {
    Memory memory;
    (void)memory.start(false, true);
    for (std::uint32_t i = 1; i <= 12; ++i) {
        CHECK_FALSE(memory.start(true, true));
        CHECK(memory.last_count == i);  // VersionGuard still sees them all
    }
    CHECK(memory.crash());  // nothing to go back to, so the trial was ended
}

TEST_CASE("reduced start: the same version put in again is on trial with everything, also after a crash") {
    Memory memory = after_five_crashes();
    for (std::uint32_t i = 0; i <= EarlyCrashes::kTooMany; ++i) {
        CHECK_FALSE(memory.start(true, true));
        CHECK(memory.last_count == i);  // counted anew
    }
    CHECK(memory.crash());
    CHECK_FALSE(memory.leaves_out_network());  // and the steps begin anew too
}

}  // namespace
