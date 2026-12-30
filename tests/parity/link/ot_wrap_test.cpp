// Vectors of specs/vectors/02-wrap.json: the millisecond counter wraps after 49.7 days (deviation D1).
#include <doctest/doctest.h>

#include <ostream>

#include "ot_simulation.h"

namespace ot3::test {
namespace {

struct SentWord {
    std::uint64_t time_ms;
    std::uint32_t word;
    bool operator==(const SentWord&) const = default;
};

std::ostream& operator<<(std::ostream& out, const SentWord& sent) {
    return out << sent.time_ms << ' ' << std::hex << sent.word << std::dec;
}

std::vector<SentWord> words_of(const json::Value& rows) {
    std::vector<SentWord> words;
    for (const json::Value& row : rows.items()) {
        words.push_back({row[0].integer<std::uint64_t>(), hexadecimal(row[1].text())});
    }
    return words;
}

Peer peer_of(const std::string& name) {
    return name == "boiler answers"  ? Peer::Answering
           : name == "boiler silent" ? Peer::BoilerSilent
                                     : Peer::Stm32Silent;
}

SimulationSetup setup_before_wrap(std::uint32_t first_pass_ms_before_wrap, std::uint64_t answer_after_ms, Peer peer,
                                  const Deviations& deviations) {
    return {.first_pass_ms = 0U - first_pass_ms_before_wrap,
            .answer_after_ms = answer_after_ms,
            .peer = peer,
            .deviations = deviations};
}

/// Runs until `end_ms` or until the original would hang; a word whose log entry hangs is not counted.
std::vector<SentWord> run(Simulation& simulation, std::uint64_t end_ms) {
    std::vector<SentWord> words;
    while (const std::optional<std::uint64_t> time_ms = simulation.step(end_ms)) {
        if (simulation.original_hangs()) {
            break;
        }
        if (simulation.sent().has_value()) {
            words.push_back({*time_ms, *simulation.sent()});
        }
    }
    return words;
}

std::string outcome_of_original(std::uint32_t first_pass_ms_before_wrap, std::uint64_t answer_after_ms, Peer peer,
                                std::vector<SentWord>& words) {
    constexpr std::uint64_t kObservedMs = 60'000;
    Simulation simulation(setup_before_wrap(first_pass_ms_before_wrap, answer_after_ms, peer, kOriginal));
    words = run(simulation, first_pass_ms_before_wrap + kObservedMs);
    if (simulation.original_hangs()) {
        return "time stamp loop";
    }
    return words.back().time_ms < first_pass_ms_before_wrap ? "silent" : "goes on";
}

TEST_CASE("02-wrap: what we have to send") {
    const json::Value vectors = load_vectors("02-wrap.json");
    REQUIRE(vectors["cases"].size() == 8);
    for (const json::Value& row : vectors["cases"].items()) {
        const auto before_ms = row["first_pass_ms_before_wrap"].integer<std::uint32_t>();
        const std::vector<SentWord> required = words_of(row["required_sent"]);
        const Peer peer = peer_of(row["link"].text());
        CAPTURE(before_ms);
        CAPTURE(row["link"].text());
        Deviations only_d1 = kOriginal;
        only_d1.wrap_safe_timers = true;
        for (const Deviations& deviations : {only_d1, Deviations{}}) {
            Simulation simulation(
                setup_before_wrap(before_ms, row["answer_after_ms"].integer<std::uint64_t>(), peer, deviations));
            CHECK(run(simulation, required.back().time_ms + 1) == required);
        }
    }
}

TEST_CASE("02-wrap: what the original does") {
    const json::Value vectors = load_vectors("02-wrap.json");
    for (const json::Value& row : vectors["cases"].items()) {
        const auto before_ms = row["first_pass_ms_before_wrap"].integer<std::uint32_t>();
        CAPTURE(before_ms);
        CAPTURE(row["link"].text());
        std::vector<SentWord> words;
        CHECK(outcome_of_original(before_ms, row["answer_after_ms"].integer<std::uint64_t>(),
                                  peer_of(row["link"].text()), words) == row["original"].text());
        const std::vector<SentWord> last = words_of(row["original_sent"]);
        REQUIRE(words.size() >= last.size());
        CHECK(std::vector<SentWord>(words.end() - static_cast<std::ptrdiff_t>(last.size()), words.end()) == last);
    }
}

TEST_CASE("02-wrap: share of both outcomes") {
    constexpr std::uint32_t kStartTimes = 330;
    constexpr std::uint32_t kStepMs = 10;
    constexpr std::uint32_t kFirstMs = 10'000;
    const json::Value vectors = load_vectors("02-wrap.json");
    REQUIRE(vectors["share"]["rows"].size() == 9);
    for (const json::Value& row : vectors["share"]["rows"].items()) {
        int silent = 0;
        int loops = 0;
        for (std::uint32_t i = 0; i < kStartTimes; ++i) {
            std::vector<SentWord> words;
            const std::string outcome =
                outcome_of_original(kFirstMs + i * kStepMs, row[0].integer<std::uint64_t>(), Peer::Answering, words);
            silent += outcome == "silent" ? 1 : 0;
            loops += outcome == "time stamp loop" ? 1 : 0;
        }
        CAPTURE(number_or_nan(row[0]));
        CHECK(silent == row[1].integer<int>());
        CHECK(loops == row[2].integer<int>());
    }
}

TEST_CASE("02-wrap: long_run") {
    const json::Value vectors = load_vectors("02-wrap.json");
    const json::Value& row = vectors["long_run"];
    const auto before_ms = row["first_pass_ms_before_wrap"].integer<std::uint32_t>();
    const std::uint64_t end_ms = before_ms + row["observed_after_wrap_ms"].integer<std::uint64_t>();
    Simulation simulation(
        setup_before_wrap(before_ms, row["answer_after_ms"].integer<std::uint64_t>(), Peer::Answering, kOriginal));
    const std::vector<SentWord> words = run(simulation, end_ms);
    const std::vector<SentWord> last = words_of(row["last_words"]);
    CHECK_FALSE(simulation.original_hangs());
    CHECK(std::vector<SentWord>(words.end() - static_cast<std::ptrdiff_t>(last.size()), words.end()) == last);
    const link::OpenThermLink& link = simulation.fixture().link;
    CHECK_FALSE(link.adapter.is_idle());
    CHECK_FALSE(link.adapter.is_waiting());
    CHECK(link.presence.is_lost(simulation.fixture().now_ms) == flag_of(row["lost"]));
    CHECK(static_cast<double>(simulation.fixture().control.inputs.flow_c) == number_or_nan(row["flow"]));
}

}  // namespace
}  // namespace ot3::test
