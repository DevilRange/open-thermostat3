// B184: pushed temperatures that the broker had kept: of unknown age, and handed out at every connection.
#include <doctest/doctest.h>

#include <cstdint>

#include "original_behaviour.h"
#include "ot3/pushed_temperature.h"

namespace {

using namespace ot3::control;
using ot3::Deviations;

constexpr std::uint32_t kStartMs = 10'000;
constexpr std::uint32_t kLimitMs = 960'000;

struct Bench {
    explicit Bench(const Deviations& deviations = {}) : pushed(deviations) { pushed.enable(true); }

    [[nodiscard]] PushResult keep(std::uint32_t now_ms, float value_c) {
        pushed.update(now_ms);
        return pushed.push(now_ms, value_c, Arrival::Kept);
    }
    [[nodiscard]] PushResult send(std::uint32_t now_ms, float value_c) {
        pushed.update(now_ms);
        return pushed.push(now_ms, value_c);
    }
    [[nodiscard]] SensorReading at(std::uint32_t now_ms) {
        pushed.update(now_ms);
        return pushed.reading(now_ms);
    }
    PushedTemperature pushed;
};

}  // namespace

TEST_CASE("B184: after a start a kept value counts at once, for 960 s; the next connections do not make it younger") {
    Bench bench;
    CHECK(bench.keep(kStartMs, 20.0F) == PushResult::Taken);
    CHECK(bench.at(kStartMs).good);
    CHECK(bench.at(kStartMs).value_c == 20.0F);
    CHECK(bench.keep(kStartMs + kLimitMs - 1'000, 20.0F) == PushResult::Outdated);
    CHECK(bench.pushed.age_ms(kStartMs + kLimitMs - 1'000) == kLimitMs - 1'000);
    CHECK(bench.pushed.taken() == 1);
    CHECK(bench.at(kStartMs + kLimitMs).good);
    CHECK_FALSE(bench.at(kStartMs + kLimitMs + 1).good);
}

TEST_CASE("B184: a kept value that comes in the middle of a pass is good in this pass, and the next login ignores it") {
    Bench bench;
    CHECK(bench.pushed.push(kStartMs + 50, 20.0F, Arrival::Kept) == PushResult::Taken);
    CHECK(bench.at(kStartMs).good);
    CHECK(bench.pushed.push(kStartMs + 90, 20.0F, Arrival::Kept) == PushResult::Outdated);
    CHECK(bench.at(kStartMs + 50 + kLimitMs).good);
    CHECK_FALSE(bench.at(kStartMs + 51 + kLimitMs).good);
}

TEST_CASE("B184: a kept value does not wake one that has expired; a live one does") {
    Bench bench;
    CHECK(bench.keep(kStartMs, 20.0F) == PushResult::Taken);
    CHECK_FALSE(bench.at(kStartMs + kLimitMs + 1).good);
    for (std::uint32_t minutes = 17; minutes < 100; minutes += 15) {
        CHECK(bench.keep(kStartMs + minutes * 60'000, 20.0F) == PushResult::Outdated);
        CHECK_FALSE(bench.at(kStartMs + minutes * 60'000).good);
    }
    CHECK(bench.send(kStartMs + 7'200'000, 20.5F) == PushResult::Taken);
    CHECK(bench.at(kStartMs + 7'200'000).good);
}

TEST_CASE("B184: a kept value after a live one is ignored, also if the live one came by HTTP or has expired") {
    Bench bench;
    CHECK(bench.send(kStartMs, 20.0F) == PushResult::Taken);
    CHECK(bench.keep(kStartMs + 1'000, 5.0F) == PushResult::Outdated);
    CHECK(bench.at(kStartMs + 1'000).value_c == 20.0F);
    CHECK_FALSE(bench.at(kStartMs + kLimitMs + 1).good);
    CHECK(bench.keep(kStartMs + kLimitMs + 2, 5.0F) == PushResult::Outdated);
    CHECK_FALSE(bench.at(kStartMs + kLimitMs + 2).good);
}

TEST_CASE("B184: the first live value after a kept one is taken however far away it is, the next ones are compared") {
    Bench bench;
    CHECK(bench.keep(kStartMs, 5.0F) == PushResult::Taken);
    CHECK(bench.send(kStartMs + 1'000, 21.0F) == PushResult::Taken);
    CHECK(bench.at(kStartMs + 1'000).value_c == 21.0F);
    CHECK(bench.send(kStartMs + 2'000, 5.0F) == PushResult::Jump);
    CHECK(bench.at(kStartMs + 2'000).value_c == 21.0F);
}

TEST_CASE("B184: a kept value between a jump and its confirmation changes nothing") {
    Bench bench;
    CHECK(bench.send(kStartMs, 20.0F) == PushResult::Taken);
    CHECK(bench.send(kStartMs + 1'000, 35.0F) == PushResult::Jump);
    CHECK(bench.keep(kStartMs + 2'000, 35.0F) == PushResult::Outdated);
    CHECK(bench.send(kStartMs + 3'000, 35.0F) == PushResult::Taken);
}

TEST_CASE("B184: a kept value that is refused leaves the place for the next one") {
    Bench bench;
    CHECK(bench.keep(kStartMs, 300.0F) == PushResult::OutOfRange);
    bench.pushed.enable(false);
    CHECK(bench.keep(kStartMs, 20.0F) == PushResult::OtherSource);
    bench.pushed.enable(true);
    CHECK(bench.keep(kStartMs, 20.0F) == PushResult::Taken);
}

TEST_CASE("B184: without the switch a kept value is like any other, as in the original") {
    Deviations deviations;
    deviations.kept_values_only_at_start = false;
    for (const Deviations& fixes : {deviations, ot3::test::as_the_original()}) {
        Bench bench(fixes);
        CHECK(bench.keep(kStartMs, 20.0F) == PushResult::Taken);
        CHECK(bench.keep(kStartMs + 60'000, 21.0F) == PushResult::Taken);
        CHECK(bench.at(kStartMs + 60'000).value_c == 21.0F);
        CHECK(bench.pushed.age_ms(kStartMs + 60'000) == 0U);
        CHECK(bench.send(kStartMs + 61'000, 35.0F) == PushResult::Jump);  // 14 K and 67 %
    }
}
