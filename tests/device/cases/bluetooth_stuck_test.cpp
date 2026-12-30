// A radio that never reports the end of what NimBLE has begun: NimBLE then refuses the next connection or scan for ever
// (O1 in the names below). Until when Bluetooth is back is our own choice; the original has no rule for it.
#include <doctest/doctest.h>
#include <unistd.h>

#include <cstdint>
#include <cstdio>
#include <functional>
#include <memory>
#include <string>

#include "bluetooth_bench.h"

namespace {

using ot3::control::RoomSource;
using ot3::device_test::Bench;
using ot3::device_test::packet_with;
using ot3::device_test::run_bench;
using ot3::sim::Broadcast;
using ot3::sim::StockThermometer;
using Fault = StockThermometer::Fault;

constexpr const char* kReset = "ble_hs_sched_reset";
constexpr std::uint32_t kMinuteMs = 60'000;
constexpr std::uint32_t kReadEveryMs = 120'000;
constexpr std::uint32_t kStuckMs = 68'000;
constexpr std::uint32_t kReadAgainMs = 8'000;  // after a refusal every 5 s, and the read

const Broadcast kStockPacket{
    .address = {0xA4, 0xC1, 0x38, 0x12, 0x34, 0x56},
    .rssi_dbm = -60,
    .data = {0x02, 0x01, 0x06, 0x11, 0x16, 0x95, 0xFE, 0x50, 0x51, 0x52, 0x53,
             0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5A, 0x5B, 0x5C, 0x5D},
};

StockThermometer& thermometer(Bench& bench) {
    return bench.board.radio().link().thermometer();
}

std::uint32_t values(Bench& bench) {
    return bench.part.thermometer().statistics().received();
}

/// The first value of a thermometer that is read over a connection. It takes less than a second.
void meet(Bench& bench, Fault fault = Fault::None) {
    thermometer(bench) = {.address = kStockPacket.address, .value = {0x59, 0x08, 0x2D, 0xAB, 0x0B}, .fault = fault};
    bench.pass();
    bench.hear(kStockPacket);
    bench.run_for(1'000);
    REQUIRE(bench.reading().good);
}

/// Connected mode with an attempt that never ends.
void hang_attempt(Bench& bench) {
    meet(bench);
    thermometer(bench).fault = Fault::NeverConnects;
    bench.run_for(kReadEveryMs);
    REQUIRE(bench.board.radio().link().is_connecting());
    thermometer(bench).fault = Fault::None;
}

/// Everything that is logged meanwhile.
std::string log_of(const std::function<void()>& run) {
    const std::unique_ptr<std::FILE, int (*)(std::FILE*)> file(std::tmpfile(), &std::fclose);
    REQUIRE(file != nullptr);
    std::fflush(stdout);
    const int console = dup(STDOUT_FILENO);
    dup2(fileno(file.get()), STDOUT_FILENO);
    run();
    std::fflush(stdout);
    dup2(console, STDOUT_FILENO);
    close(console);
    std::rewind(file.get());
    std::string text;
    for (int character = std::fgetc(file.get()); character != EOF; character = std::fgetc(file.get())) {
        text.push_back(static_cast<char>(character));
    }
    return text;
}

}  // namespace

TEST_CASE("O1: the end of a connection never comes after a good read: the next value comes all the same") {
    const ot3::sim::Trace trace = run_bench([](Bench& bench) {
        meet(bench, Fault::NeverCloses);
        CHECK(bench.board.radio().link().is_open());
        bench.run_for(kReadEveryMs + kStuckMs - 2'000);
        CHECK(values(bench) == 1);
        bench.run_for(2'000 + kReadAgainMs);
        CHECK(values(bench) == 2);
        CHECK(bench.reading().good);
        // It stays like that, and the value never fails.
        for (int minute = 0; minute < 50; ++minute) {
            bench.run_for(60'000);
            CHECK(bench.reading().good);
        }
        CHECK(values(bench) >= 16);
    });
    CHECK(trace.count(kReset) >= 15);
}

TEST_CASE("O1: an attempt to connect never ends: the next value comes all the same") {
    const ot3::sim::Trace trace = run_bench([](Bench& bench) {
        hang_attempt(bench);
        bench.run_for(12'000 + 5'000 + kStuckMs + kReadAgainMs);
        CHECK(values(bench) == 2);
        CHECK(bench.reading().good);
        bench.run_for(50 * kMinuteMs);
        CHECK(bench.reading().good);
        CHECK(values(bench) >= 25);
    });
    CHECK(trace.count(kReset) == 1);
}

TEST_CASE("O1: while an attempt hangs another thermometer is chosen, one that is only listened to") {
    const ot3::sim::Trace trace = run_bench([](Bench& bench) {
        hang_attempt(bench);
        bench.address = "a4:c1:38:12:34:57";
        bench.run_for(kStuckMs + 2'000);
        bench.hear(packet_with(2'150, 1, 0x57));
        CHECK(bench.reading().good);
        CHECK(bench.reading().value_c == 21.5F);
    });
    CHECK(trace.count(kReset) == 1);
}

TEST_CASE("O1: with a thermometer that is only listened to the log soon says that the radio works again") {
    const std::string log = log_of([] {
        run_bench([](Bench& bench) {
            hang_attempt(bench);
            bench.address = "a4:c1:38:12:34:57";
            bench.run_for(kStuckMs + 2'000 + 12'000);  // one scan takes 10 s
        });
    });
    CHECK(log.find("the radio does not finish what it began, reset 1\n") != std::string::npos);
    CHECK(log.find("the radio works again after 1 resets\n") != std::string::npos);
}

TEST_CASE("O1: while an attempt hangs the source is changed: the search of the user works again") {
    const ot3::sim::Trace trace = run_bench([](Bench& bench) {
        hang_attempt(bench);
        bench.source = RoomSource::Builtin;
        bench.run_for(20'000);
        CHECK_FALSE(bench.part.start_search(ot3::board::now_ms()));
        bench.run_for(kStuckMs + 1'000);
        CHECK(bench.part.start_search(ot3::board::now_ms()));
        bench.hear(packet_with(2'150, 1));
        CHECK(bench.part.found().size() == 1);
        bench.run_for(32'000);
        CHECK_FALSE(bench.part.is_searching());
        CHECK_FALSE(bench.board.radio().is_scanning());
    });
    CHECK(trace.count(kReset) == 1);
}

TEST_CASE("O1: while an attempt hangs a search is refused at once, and works after the reset") {
    const ot3::sim::Trace trace = run_bench([](Bench& bench) {
        hang_attempt(bench);
        bench.run_for(12'000 + 5'000 + kStuckMs - 12'000);
        CHECK_FALSE(bench.part.start_search(ot3::board::now_ms()));
        CHECK_FALSE(bench.part.is_searching());
        bench.run_for(14'000);
        CHECK(bench.part.start_search(ot3::board::now_ms()));
        bench.hear(packet_with(2'150, 1));
        CHECK(bench.part.found().size() == 1);
    });
    CHECK(trace.count(kReset) == 1);
}

TEST_CASE(
    "O1: a search that goes well is not cut off, although the end of a connection hangs; then the values return") {
    run_bench([](Bench& bench) {
        meet(bench, Fault::NeverCloses);
        bench.run_for(kReadEveryMs + 50'000);
        CHECK(bench.part.start_search(ot3::board::now_ms()));
        bench.run_for(29'000);  // 68 s after the first refusal lie in here
        CHECK(bench.part.is_searching());
        CHECK(bench.board.radio().is_scanning());
        bench.hear(packet_with(2'150, 1, 0x57));
        CHECK(bench.part.found().size() == 1);
        bench.run_for(2'000);
        CHECK_FALSE(bench.part.is_searching());
        bench.hear(kStockPacket);
        bench.run_for(kStuckMs + kReadAgainMs);
        CHECK(values(bench) == 2);
    });
}

TEST_CASE("O1: the radio refuses to end a scan, so no connection can begin: the first value comes all the same") {
    const ot3::sim::Trace trace = run_bench([](Bench& bench) {
        thermometer(bench) = {.address = kStockPacket.address, .value = {0x59, 0x08, 0x2D, 0xAB, 0x0B}};
        bench.pass();
        bench.board.radio().refuse_ends();
        bench.hear(kStockPacket);
        bench.run_for(kStuckMs - 2'000);
        CHECK(values(bench) == 0);
        bench.run_for(2'000 + kReadAgainMs);
        CHECK(values(bench) == 1);
    });
    CHECK(trace.count(kReset) == 1);
}

TEST_CASE("the radio is never reset because a thermometer is silent or a connection closes slowly") {
    const std::function<void(Bench&)> hours[] = {
        [](Bench& bench) {  // heard once, then its battery is empty or it is switched off
            bench.pass();
            bench.hear(packet_with(2'150, 1));
            bench.run_for(55 * kMinuteMs);
            CHECK(bench.has_failed());
        },
        [](Bench& bench) {  // never heard at all
            bench.run_for(55 * kMinuteMs);
            CHECK(bench.has_failed());
        },
        [](Bench& bench) {
            meet(bench);
            thermometer(bench).fault = Fault::OutOfReach;
            bench.run_for(55 * kMinuteMs);
            CHECK(bench.has_failed());
        },
        [](Bench& bench) {  // after a failed read the next one is refused for 40 s
            meet(bench, Fault::ClosesLate);
            thermometer(bench).value.pop_back();
            bench.run_for(55 * kMinuteMs);
            CHECK(bench.has_failed());
        },
        [](Bench& bench) {
            bench.board.radio().refuse_scans(3);
            bench.run_for(55 * kMinuteMs);
        },
        [](Bench& bench) {  // refused once, and then nobody asks any more
            bench.source = RoomSource::Builtin;
            bench.pass();
            bench.board.radio().refuse_scans(1);
            CHECK_FALSE(bench.part.start_search(ot3::board::now_ms()));
            bench.run_for(55 * kMinuteMs);
        },
    };
    for (const auto& hour : hours) {
        CHECK(run_bench(hour).count(kReset) == 0);
    }
}

TEST_CASE("O1: a radio that does not answer the reset either: nobody waits, and it is back as soon as it answers") {
    const ot3::sim::Trace trace = run_bench([](Bench& bench) {
        meet(bench, Fault::NeverCloses);
        bench.board.radio().fall_silent_at_reset();
        bench.run_for(kReadEveryMs + kStuckMs + kReadAgainMs);
        CHECK(values(bench) == 1);
        const std::uint32_t start_ms = ot3::board::now_ms();
        bench.run_for(10 * kMinuteMs);
        CHECK(ot3::board::now_ms() - start_ms < (10 * kMinuteMs) + 100);
        CHECK(bench.has_failed());
        const std::uint32_t age_s = bench.part.age_ms(ot3::board::now_ms()).value_or(0) / 1'000;
        CHECK(age_s >= 795);  // since the last value: 120 + 68 + 8 + 600 s
        CHECK(age_s <= 798);
        bench.board.radio().set_answering(true);
        bench.run_for(kReadAgainMs);
        CHECK(values(bench) == 2);
        CHECK(bench.reading().good);
    });
    CHECK(trace.count(kReset) == 1);
}

TEST_CASE("O1: resets that do not help come at growing intervals, and the value fails after its usual time") {
    const ot3::sim::Trace trace = run_bench([](Bench& bench) {
        hang_attempt(bench);
        thermometer(bench).fault = Fault::NeverConnects;
        bench.run_for(121'000);
        CHECK(bench.has_failed());  // 240 s after the only value, however often the radio is reset
        bench.run_for(54 * kMinuteMs);
        CHECK(values(bench) == 1);
    });
    CHECK(trace.count(kReset) == 5);  // after 68, 136, 272, 544 and 1,088 s of refusals
}

TEST_CASE("O1: three hundred resets one after the other leave nothing behind") {
    constexpr std::uint32_t kPassMs = 1'000;
    constexpr std::uint32_t kEndMs = 60'000'000;
    const ot3::sim::Trace trace = run_bench(
        [](Bench& bench) {
            meet(bench, Fault::NeverCloses);
            while (ot3::board::now_ms() < kEndMs - 300'000) {
                bench.part.pass(ot3::board::now_ms(), bench.source, bench.address);
                ot3::board::wait_ms(kPassMs);
                REQUIRE(bench.reading().good);
            }
            thermometer(bench).fault = Fault::None;
            bench.run_for(200'000);
            CHECK_FALSE(bench.board.radio().link().is_open());
            CHECK_FALSE(bench.board.radio().link().is_connecting());
            CHECK(bench.part.start_search(ot3::board::now_ms()));
            bench.run_for(32'000);
            CHECK_FALSE(bench.part.is_searching());
        },
        {}, kEndMs);
    CHECK(trace.count(kReset) >= 300);
}
