// The whole link for 60 simulated days, with all deviations on. The millisecond counter wraps after 49.7 days; the
// original stops sending there (D1). Compares with no vector: the original has no such run to compare with.
#include <doctest/doctest.h>

#include <algorithm>

#include "ot3/ot_data_id.h"
#include "ot3/ot_frame.h"
#include "ot_simulation.h"

namespace ot3::test {
namespace {

constexpr std::uint64_t kDayMs = 86'400'000;
constexpr std::uint64_t kRunMs = 60 * kDayMs;
constexpr std::uint64_t kLostAfterMs = 60'000;

struct Summary {
    std::uint64_t words = 0;
    std::uint64_t longest_gap_ms = 0;
    std::uint64_t status_words = 0;
    std::uint64_t heating_requests = 0;  ///< status words with CH enable
    std::uint64_t last_heating_request_ms = 0;
};

Summary run(Simulation& simulation, std::uint64_t end_ms) {
    Summary summary;
    std::uint64_t last_word_ms = 0;
    while (const std::optional<std::uint64_t> time_ms = simulation.step(end_ms)) {
        if (!simulation.sent().has_value()) {
            continue;
        }
        ++summary.words;
        summary.longest_gap_ms = std::max(summary.longest_gap_ms, *time_ms - last_word_ms);
        last_word_ms = *time_ms;
        const link::Frame frame = link::parse_word(*simulation.sent());
        if (frame.data_id != link::data_id::kStatus) {
            continue;
        }
        ++summary.status_words;
        if ((link::high_byte(frame.data) & 1U) != 0) {
            ++summary.heating_requests;
            summary.last_heating_request_ms = *time_ms;
        }
    }
    summary.longest_gap_ms = std::max(summary.longest_gap_ms, end_ms - last_word_ms);
    return summary;
}

TEST_CASE("60 days with a boiler that answers: never a pause, always the request for heat") {
    Simulation simulation({.first_pass_ms = 0, .answer_after_ms = 100, .deviations = {}});
    const Summary summary = run(simulation, kRunMs);
    CHECK(summary.longest_gap_ms == 600);
    CHECK(summary.words == 2 * (kRunMs / 1000));
    CHECK(summary.heating_requests == summary.status_words);
    CHECK(summary.status_words > summary.words / 6);
    CHECK_FALSE(simulation.original_hangs());
}

TEST_CASE("60 days without a boiler: keeps asking, and never requests heat after the first minute") {
    Simulation simulation({.first_pass_ms = 0, .peer = Peer::BoilerSilent, .deviations = {}});
    const Summary summary = run(simulation, kRunMs);
    CHECK(summary.longest_gap_ms <= 1500);
    CHECK(summary.status_words > 0);
    CHECK(summary.last_heating_request_ms <= kLostAfterMs);
    CHECK_FALSE(simulation.original_hangs());
}

TEST_CASE("a silent STM32 across the counter wrap: keeps asking") {
    Simulation simulation(
        {.first_pass_ms = 0U - static_cast<std::uint32_t>(kDayMs), .peer = Peer::Stm32Silent, .deviations = {}});
    const Summary summary = run(simulation, 2 * kDayMs);
    CHECK(summary.longest_gap_ms <= 2100);
    CHECK(summary.last_heating_request_ms <= kLostAfterMs);
}

TEST_CASE("the boiler comes back after 55 days: heating is requested again") {
    constexpr std::uint64_t kBackMs = 2 * kDayMs;
    Simulation simulation(
        {.first_pass_ms = 0U - static_cast<std::uint32_t>(kDayMs), .peer = Peer::BoilerSilent, .deviations = {}});
    simulation.run_until(kBackMs / 2);
    for (int i = 0; i < 3; ++i) {
        simulation.skip(static_cast<std::uint32_t>(18 * kDayMs));
        simulation.run_until(kBackMs - kDayMs / 2 + static_cast<std::uint64_t>(i) * kLostAfterMs);
    }
    simulation.run_until(kBackMs);
    CHECK(simulation.fixture().link.presence.is_lost(simulation.fixture().now_ms));
    simulation.set_peer(Peer::Answering);
    const Summary summary = run(simulation, kBackMs + kLostAfterMs);
    CHECK(summary.heating_requests > 0);
    CHECK_FALSE(simulation.fixture().link.presence.is_lost(simulation.fixture().now_ms));
}

}  // namespace
}  // namespace ot3::test
