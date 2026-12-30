// B145: the modulation limit (ID 14) counts as sent once the boiler has heard it.
// B18 and B79: the boiler has to get its hot-water setpoint (ID 56) and its own maximum (ID 57) back, also if the link
// fails just then. Only a write that the boiler refuses or ignores is one of the three attempts.
#include <doctest/doctest.h>

#include <array>

#include "ot3/ot_data_id.h"
#include "ot3/ot_frame.h"
#include "ot_simulation.h"

namespace ot3::test {
namespace {

constexpr std::uint64_t kMinuteMs = 60'000;
constexpr std::uint64_t kHourMs = 60 * kMinuteMs;

/// A boiler that keeps a value of ours which has just become wrong: that of a boost, or the user's limit.
class WrongValue {
public:
    explicit WrongValue(std::uint8_t data_id) : id_(data_id), simulation_({.deviations = {}}) {
        link::OpenThermLink& link = simulation_.fixture().link;
        simulation_.set_value(link::data_id::kChBounds, 0x5014);
        simulation_.fixture().control.inputs.hot_water_enabled = false;
        link.settings.dhw_setpoint_c = 50.0F;
        link.settings.max_ch_setpoint_c = 55;
        link.dhw_boost.start(simulation_.fixture().now_ms, 60, 60.0F);
        run(10 * kMinuteMs);
        CHECK(value_c() == (is_boost() ? 60 : 55));
        if (is_boost()) {
            link.dhw_boost.start(simulation_.fixture().now_ms, 0, 60.0F);
        } else {
            link.settings.max_ch_setpoint_c = 0;
        }
    }

    /// Returns how many writes went out, without the repetitions. `react` is called after each word.
    template <typename Reaction>
    int run(std::uint64_t duration_ms, Reaction react) {
        int writes = 0;
        end_ms_ += duration_ms;
        while (simulation_.step(end_ms_).has_value()) {
            if (!simulation_.sent().has_value()) {
                continue;
            }
            const link::Frame word = link::parse_word(*simulation_.sent());
            const bool is_new = word.data_id != last_id_;  // no ID follows itself
            last_id_ = word.data_id;
            writes += is_new && word.data_id == id_ && word.type == link::MessageType::WriteData ? 1 : 0;
            react(word.data_id);
        }
        return writes;
    }
    int run(std::uint64_t duration_ms) {
        return run(duration_ms, [](std::uint8_t) {});
    }

    [[nodiscard]] Simulation& simulation() { return simulation_; }
    [[nodiscard]] std::uint8_t value_c() const { return link::high_byte(simulation_.written().at(id_)); }
    [[nodiscard]] bool is_right() const { return value_c() == (is_boost() ? 50 : 80); }

private:
    [[nodiscard]] bool is_boost() const { return id_ == link::data_id::kDhwSetpoint; }

    std::uint8_t id_;
    Simulation simulation_;
    std::uint64_t end_ms_ = 0;
    std::uint8_t last_id_ = 0;
};

constexpr std::array<std::uint8_t, 2> kIds = {link::data_id::kDhwSetpoint, link::data_id::kMaxChSetpoint};

TEST_CASE("B18, B79: the value is corrected after a silent STM32 or a cut line, however long") {
    for (const std::uint8_t id : kIds) {
        for (const Peer peer : {Peer::Stm32Silent, Peer::BoilerSilent}) {
            WrongValue test(id);
            test.simulation().set_peer(peer);
            CHECK(test.run(30 * kHourMs) > 3);
            CHECK_FALSE(test.is_right());
            test.simulation().set_peer(Peer::Answering);
            CHECK(test.run(10 * kMinuteMs) == 1);
            CHECK(test.is_right());
        }
    }
}

TEST_CASE("B18, B79: the value is corrected although the STM32 is silent at every write so far") {
    for (const std::uint8_t id : kIds) {
        WrongValue test(id);
        test.simulation().set_peer_for(id, Peer::Stm32Silent);
        CHECK(test.run(3 * kHourMs) > 3);
        test.simulation().set_peer_for(id, Peer::Answering);
        CHECK(test.run(10 * kMinuteMs) == 1);
        CHECK(test.is_right());
    }
}

TEST_CASE("B18, B79: the value is corrected although the line is cut at every write so far, until the next word") {
    for (const std::uint8_t id : kIds) {
        WrongValue test(id);
        test.simulation().set_peer_for(id, Peer::BoilerSilent);
        const auto cut_line = [&test, id](std::uint8_t sent_id) {
            test.simulation().set_peer(sent_id == id ? Peer::BoilerSilent : Peer::Answering);
        };
        CHECK(test.run(3 * kHourMs, cut_line) > 3);
        test.simulation().set_peer_for(id, Peer::Answering);
        CHECK(test.run(10 * kMinuteMs) == 1);
        CHECK(test.is_right());
    }
}

TEST_CASE("B18, B79: a boiler that refuses the value, or is silent only for this ID, is asked three times") {
    for (const std::uint8_t id : kIds) {
        WrongValue invalid(id);
        invalid.simulation().refuse(id, link::MessageType::DataInvalid);
        CHECK(invalid.run(3 * kHourMs) == 3);

        WrongValue unknown(id);  // three such answers, also to a read, and the ID is no longer used at all
        unknown.simulation().refuse(id, link::MessageType::UnknownDataId);
        CHECK(unknown.run(3 * kHourMs) <= 3);

        WrongValue silent(id);
        silent.simulation().set_peer_for(id, Peer::BoilerSilent);
        CHECK(silent.run(10 * kHourMs) == 3);
        CHECK_FALSE(silent.is_right());
    }
}

constexpr std::array<Deviations, 2> kLimitFixes = {only(&Deviations::modulation_limit_counts_if_heard), Deviations{}};

/// The user has just chosen a modulation limit of 60 %, to be sent three times.
Simulation with_modulation_limit(const Deviations& deviations) {
    Simulation simulation({.deviations = deviations});
    link::set_max_modulation(simulation.fixture().link, 60, false);
    return simulation;
}

/// How many words with ID 14 the boiler hears within half an hour after it was silent until `silent_until_ms`.
int count_heard_limits(Simulation simulation, Peer peer, std::uint64_t silent_until_ms) {
    simulation.set_peer(peer);
    simulation.run_until(silent_until_ms);
    simulation.set_peer(Peer::Answering);
    int count = 0;
    while (simulation.step(silent_until_ms + 30 * kMinuteMs).has_value()) {
        const link::Frame answer = link::parse_word(simulation.received().value_or(0));
        count += answer.data_id == link::data_id::kMaxModulation ? 1 : 0;
    }
    return count;
}

TEST_CASE("B145: the boiler gets the modulation limit three times after a silence, however long") {
    struct Row {
        Peer peer;
        std::uint64_t silent_ms;
        int original;
    };
    constexpr std::array<Row, 6> kRows = {{{Peer::BoilerSilent, 12 * kMinuteMs, 3},
                                           {Peer::BoilerSilent, kHourMs, 2},
                                           {Peer::BoilerSilent, 6 * kHourMs, 0},
                                           {Peer::Stm32Silent, 12 * kMinuteMs, 0},
                                           {Peer::Stm32Silent, kHourMs, 0},
                                           {Peer::Stm32Silent, 6 * kHourMs, 0}}};
    for (const Row& row : kRows) {
        CAPTURE(row.silent_ms);
        CHECK(count_heard_limits(with_modulation_limit(kOriginal), row.peer, row.silent_ms) == row.original);
        for (const Deviations& fixes : kLimitFixes) {
            CHECK(count_heard_limits(with_modulation_limit(fixes), row.peer, row.silent_ms) == 3);
        }
    }
}

TEST_CASE("B145: a silence between the first and the second word with the limit does not count either") {
    const auto count_heard = [](const Deviations& deviations, Peer peer) {
        Simulation simulation = with_modulation_limit(deviations);
        std::uint64_t now_ms = 0;
        bool is_heard = false;
        while (!is_heard) {
            now_ms = simulation.step(kHourMs).value();
            is_heard = link::parse_word(simulation.received().value_or(0)).data_id == link::data_id::kMaxModulation;
        }
        return 1 + count_heard_limits(simulation, peer, now_ms + 6 * kHourMs);
    };
    for (const Peer peer : {Peer::BoilerSilent, Peer::Stm32Silent}) {
        CHECK(count_heard(kOriginal, peer) == 1);
        for (const Deviations& fixes : kLimitFixes) {
            CHECK(count_heard(fixes, peer) == 3);
        }
    }
}

TEST_CASE("B145: a boiler that answers every word, or ignores only this ID, gets the same words as before") {
    using Change = void (*)(Simulation&);
    for (const Change prepare : std::array<Change, 4>{
             [](Simulation& /*usual boiler*/) {},
             [](Simulation& s) { s.refuse(link::data_id::kMaxModulation, link::MessageType::UnknownDataId); },
             [](Simulation& s) { s.refuse(link::data_id::kMaxModulation, link::MessageType::DataInvalid); },
             [](Simulation& s) { s.set_peer_for(link::data_id::kMaxModulation, Peer::BoilerSilent); }}) {
        for (const Deviations& fixes : kLimitFixes) {
            Simulation original = with_modulation_limit(kOriginal);
            Simulation fixed = with_modulation_limit(fixes);
            prepare(original);
            prepare(fixed);
            bool are_same = true;
            int limits = 0;
            while (are_same && original.step(50 * kMinuteMs).has_value()) {
                (void)fixed.step(50 * kMinuteMs);
                are_same = original.sent() == fixed.sent() && original.received() == fixed.received();
                const link::Frame word = link::parse_word(fixed.sent().value_or(0));
                limits += word.data_id == link::data_id::kMaxModulation ? 1 : 0;
            }
            CHECK(are_same);
            CHECK(limits >= 3);  // more only with the repetitions of an ignored word
        }
    }
}

}  // namespace
}  // namespace ot3::test
