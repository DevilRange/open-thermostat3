// Decision 0006 for the link alone, second part: what happens while the condition of a fix is true, and that the fixed
// and the original link agree again afterwards, within the time given in each case.
#include <doctest/doctest.h>

#include <array>
#include <limits>

#include "ot3/ot_frame.h"
#include "ot_simulation.h"

namespace ot3::test {
namespace {

constexpr std::uint64_t kMinuteMs = 60'000;
constexpr std::uint32_t kDayMs = 86'400'000;
constexpr std::uint64_t kAllIdsMs = 85'000;  ///< every slow ID has had its turn
constexpr std::uint16_t kNever = 0xFFFF;

/// The original, and the link with one fix or with all. Both get the same input.
class Comparison {
public:
    explicit Comparison(const Deviations& fixes) : original_({.deviations = kOriginal}), fixed_({.deviations = fixes}) {
        both([](Simulation& s) {
            s.set_value(link::data_id::kChBounds, 0x5014);
            s.set_value(link::data_id::kMaxChSetpoint, 0x5000);
            s.fixture().link.settings.dhw_setpoint_c = 50.0F;
        });
    }

    template <typename Change>
    void both(Change change) {
        change(original_);
        change(fixed_);
    }
    void run(std::uint64_t duration_ms) {
        now_ms_ += duration_ms;
        both([this](Simulation& s) { s.run_until(now_ms_); });
    }

    [[nodiscard]] Simulation& original() { return original_; }
    [[nodiscard]] Simulation& fixed() { return fixed_; }

    /// The boiler has got the same values, and we have the same picture of it.
    [[nodiscard]] bool agree() {
        const States before = snapshot(original_.fixture());
        return original_.written() == fixed_.written() &&
               compare_changes(before, snapshot(fixed_.fixture()), json::parse("{}")).empty();
    }

private:
    Simulation original_;
    Simulation fixed_;
    std::uint64_t now_ms_ = 0;
};

/// Each test runs with its fix alone and with all of them.
std::array<Deviations, 2> alone_and_with_all(bool Deviations::* fix) {
    Deviations alone = kOriginal;
    alone.*fix = true;
    return {alone, Deviations{}};
}

/// Whole degrees that the boiler was given last for an ID.
std::uint16_t degrees(const Simulation& simulation, std::uint8_t data_id) {
    const auto found = simulation.written().find(data_id);
    return found == simulation.written().end() ? kNever : link::high_byte(found->second);
}

std::uint16_t dhw_c(const Simulation& simulation) {
    return degrees(simulation, link::data_id::kDhwSetpoint);
}
std::uint16_t ch_limit_c(const Simulation& simulation) {
    return degrees(simulation, link::data_id::kMaxChSetpoint);
}

void start_boost(Simulation& simulation) {
    simulation.fixture().link.dhw_boost.start(simulation.fixture().now_ms, 10, 60.0F);
}

TEST_CASE("B18: a new setpoint reaches the boiler when hot water is switched on again") {
    for (const Deviations& fixes : alone_and_with_all(&Deviations::no_dhw_setpoint_while_off)) {
        Comparison links(fixes);
        links.run(5 * kMinuteMs);
        CHECK(links.agree());
        links.both([](Simulation& s) {
            s.fixture().control.inputs.hot_water_enabled = false;
            s.fixture().link.settings.dhw_setpoint_c = 55.0F;
        });
        links.run(5 * kMinuteMs);
        CHECK(dhw_c(links.original()) == 55);
        CHECK(dhw_c(links.fixed()) == 50);
        links.both([](Simulation& s) { s.fixture().control.inputs.hot_water_enabled = true; });
        links.run(kAllIdsMs);
        CHECK(dhw_c(links.fixed()) == 55);
        CHECK(links.agree());
    }
}

TEST_CASE("B18: after a boost with hot water off the boiler has the own setpoint again") {
    for (const Deviations& fixes : alone_and_with_all(&Deviations::no_dhw_setpoint_while_off)) {
        Comparison links(fixes);
        links.both([](Simulation& s) { s.fixture().control.inputs.hot_water_enabled = false; });
        links.run(5 * kMinuteMs);
        CHECK(links.agree());  // the own setpoint once after the start
        CHECK(dhw_c(links.fixed()) == 50);
        links.both(start_boost);
        links.run(5 * kMinuteMs);
        CHECK(dhw_c(links.original()) == 60);
        CHECK(dhw_c(links.fixed()) == 60);
        links.run(5 * kMinuteMs + kAllIdsMs);
        CHECK(dhw_c(links.fixed()) == 50);
        CHECK(links.agree());
    }
}

TEST_CASE("B82: the boost leaves a higher setpoint alone") {
    for (const Deviations& fixes : alone_and_with_all(&Deviations::boost_never_lowers)) {
        Comparison links(fixes);
        links.both([](Simulation& s) { s.fixture().link.settings.dhw_setpoint_c = 65.0F; });
        links.both(start_boost);
        links.run(5 * kMinuteMs);
        CHECK(dhw_c(links.original()) == 60);
        CHECK(dhw_c(links.fixed()) == 65);
        links.run(5 * kMinuteMs + kAllIdsMs);
        CHECK(links.agree());
    }
}

TEST_CASE("B07: a boost does not come back after 25 days") {
    for (const Deviations& fixes : alone_and_with_all(&Deviations::boost_ends_for_good)) {
        Comparison links(fixes);
        links.both(start_boost);
        links.run(5 * kMinuteMs);
        // A steady outside temperature would be blocked by the original at the end of the hour (B10).
        links.both([](Simulation& s) { s.set_value(link::data_id::kOutsideTemperature, 0x0700); });
        links.run(10 * kMinuteMs);
        CHECK(links.agree());
        links.both([](Simulation& s) { s.skip(20 * kDayMs); });
        links.run(5 * kMinuteMs);
        CHECK(links.agree());
        links.both([](Simulation& s) { s.skip(5 * kDayMs); });
        links.run(5 * kMinuteMs);
        CHECK(dhw_c(links.original()) == 60);
        CHECK(dhw_c(links.fixed()) == 50);
    }
}

TEST_CASE("B13: the boiler is not told a room temperature of 0 degrees") {
    for (const Deviations& fixes : alone_and_with_all(&Deviations::works_without_room_value)) {
        Comparison links(fixes);
        links.both([](Simulation& s) { s.set_room(std::numeric_limits<float>::quiet_NaN()); });
        links.run(5 * kMinuteMs);
        CHECK(degrees(links.original(), link::data_id::kRoomTemperature) == 0);
        CHECK(degrees(links.fixed(), link::data_id::kRoomTemperature) == kNever);
        links.both([](Simulation& s) { s.set_room(20.0F); });
        links.run(kAllIdsMs);
        CHECK(degrees(links.fixed(), link::data_id::kRoomTemperature) == 20);
        CHECK(links.agree());
        // A room temperature that is lost later is still sent, with its last value.
        links.both([](Simulation& s) { s.set_room(std::numeric_limits<float>::quiet_NaN()); });
        links.run(5 * kMinuteMs);
        CHECK(links.agree());
    }
}

void set_ch_limit(Comparison& links, std::uint8_t limit_c) {
    links.both([limit_c](Simulation& s) { s.fixture().link.settings.max_ch_setpoint_c = limit_c; });
    links.run(2 * kAllIdsMs);  // ID 57 is read and written in turn
}

TEST_CASE("B17: a limit of 10 is not written to the boiler") {
    for (const Deviations& fixes : alone_and_with_all(&Deviations::ch_max_10_is_none)) {
        Comparison links(fixes);
        set_ch_limit(links, 10);
        CHECK(ch_limit_c(links.original()) == 10);
        CHECK(ch_limit_c(links.fixed()) == kNever);
        set_ch_limit(links, 50);
        links.run(2 * kAllIdsMs);
        CHECK(ch_limit_c(links.fixed()) == 50);
        CHECK(links.agree());
    }
}

TEST_CASE("B79: the boiler gets its own maximum back when the limit is removed") {
    for (const Deviations& fixes : alone_and_with_all(&Deviations::restore_ch_limit)) {
        Comparison links(fixes);
        set_ch_limit(links, 50);
        CHECK(links.agree());
        set_ch_limit(links, 0);
        links.run(2 * kAllIdsMs);
        CHECK(ch_limit_c(links.original()) == 50);
        CHECK(links.original().fixture().link.boiler.max_ch_setpoint_c == 50);
        CHECK(ch_limit_c(links.fixed()) == 80);
        CHECK(links.fixed().fixture().link.boiler.max_ch_setpoint_c == 80);
        set_ch_limit(links, 60);
        links.run(2 * kAllIdsMs);
        CHECK(links.agree());
    }
}

TEST_CASE("B79: a limit of 10 that the original left in the boiler is overwritten, a sensible one never") {
    for (const std::uint16_t left_over : std::array<std::uint16_t, 2>{0x0A00, 0x2800}) {
        Comparison links(Deviations{});
        links.both([left_over](Simulation& s) { s.set_value(link::data_id::kMaxChSetpoint, left_over); });
        set_ch_limit(links, 0);
        links.run(30 * kMinuteMs);
        CHECK(ch_limit_c(links.original()) == kNever);
        CHECK(ch_limit_c(links.fixed()) == (left_over == 0x0A00 ? 80 : kNever));
    }
}

TEST_CASE("B79: a boiler that refuses its maximum is asked three times") {
    Simulation simulation({.deviations = {}});
    simulation.set_value(link::data_id::kMaxChSetpoint, 0x0A00);
    int writes = 0;
    while (simulation.step(60 * kMinuteMs).has_value()) {
        const link::Frame word = link::parse_word(simulation.sent().value_or(0));
        if (word.data_id != link::data_id::kMaxChSetpoint) {
            continue;
        }
        writes += word.type == link::MessageType::WriteData ? 1 : 0;
        simulation.refuse(link::data_id::kMaxChSetpoint, link::MessageType::DataInvalid);
    }
    CHECK(writes == 3);
}

TEST_CASE("B146: the hot-water setpoint is sent within a believable range") {
    struct Row {
        std::uint16_t range;  // upper and lower end
        std::array<std::uint8_t, 3> sent_c;
    };
    constexpr std::array<std::uint8_t, 3> kSetpoints = {30, 45, 80};
    constexpr std::array<Row, 6> kRows = {{{0x3C28, {40, 45, 60}},
                                           {0x410A, {30, 45, 65}},
                                           {0x0000, kSetpoints},
                                           {0xFFFF, kSetpoints},
                                           {0x0A00, kSetpoints},
                                           {0x5046, kSetpoints}}};
    for (const Deviations& fixes : alone_and_with_all(&Deviations::dhw_setpoint_within_range)) {
        for (const Row& row : kRows) {
            CAPTURE(row.range);
            Comparison links(fixes);
            links.both([&row](Simulation& s) { s.set_value(link::data_id::kDhwBounds, row.range); });
            links.run(kAllIdsMs);
            for (std::size_t i = 0; i < kSetpoints.size(); ++i) {
                links.both([own_c = kSetpoints.at(i)](Simulation& s) {
                    s.fixture().link.settings.dhw_setpoint_c = static_cast<float>(own_c);
                });
                links.run(kAllIdsMs);
                CHECK(dhw_c(links.original()) == kSetpoints.at(i));
                CHECK(dhw_c(links.fixed()) == row.sent_c.at(i));
            }
            links.both([](Simulation& s) { s.fixture().link.settings.dhw_setpoint_c = 50.0F; });
            links.run(kAllIdsMs);
            CHECK(links.original().written() == links.fixed().written());
        }
    }
}

TEST_CASE("B146: a boost to 60 is 55 for a boiler that takes no more") {
    for (const Deviations& fixes : alone_and_with_all(&Deviations::dhw_setpoint_within_range)) {
        Comparison links(fixes);
        links.both([](Simulation& s) { s.set_value(link::data_id::kDhwBounds, 0x371E); });
        links.run(kAllIdsMs);
        links.both(start_boost);
        links.run(5 * kMinuteMs);
        CHECK(dhw_c(links.original()) == 60);
        CHECK(dhw_c(links.fixed()) == 55);
        links.run(5 * kMinuteMs + kAllIdsMs);
        CHECK(links.agree());
    }
}

TEST_CASE("B80: DATA-INVALID is no value until the next answer, and changes no word") {
    for (const Deviations& fixes : alone_and_with_all(&Deviations::invalid_data_is_no_value)) {
        Comparison links(fixes);
        links.both([](Simulation& s) { s.refuse(link::data_id::kPressure, link::MessageType::DataInvalid); });
        links.run(5 * kMinuteMs);
        CHECK(links.agree());
        CHECK(links.original().fixture().link.boiler.pressure_bar.state == link::ValueState::Valid);
        CHECK(links.fixed().fixture().link.boiler.pressure_bar.state == link::ValueState::NoValue);
        links.both([](Simulation& s) { s.accept(link::data_id::kPressure); });
        links.run(kAllIdsMs);
        CHECK(links.agree());
        CHECK(links.fixed().fixture().link.boiler.pressure_bar.state == link::ValueState::Valid);
    }
}

TEST_CASE("B10: blocks that the original has stored do not count") {
    static constexpr link::CapabilityRecord kStored = {.quarantined = 0b1'0000'0011};  // IDs 28, 27, 116
    for (const Deviations& fixes : alone_and_with_all(&Deviations::no_quarantine_for_steady_values)) {
        Comparison links(fixes);
        links.both([](Simulation& s) { link::load_capabilities(s.fixture().link, kStored); });
        links.run(5 * kMinuteMs);
        CHECK(capability_letters(links.original().fixture().link.capabilities) == "QQSSSSSSQSSSSSSSSP");
        CHECK(capability_letters(links.fixed().fixture().link.capabilities) == "QSSSSSSSSSSSSSSSSP");
    }
}

TEST_CASE("B108: a boiler that sends 131 % at its lowest power does not ignore the modulation limit") {
    const auto ignores_limit = [](Simulation& s) {
        return s.fixture().link.health.counters().modulation_limit_ignored;
    };
    for (const Deviations& fixes : alone_and_with_all(&Deviations::impossible_modulation_proves_nothing)) {
        Comparison links(fixes);
        links.both([](Simulation& s) {
            s.set_value(link::data_id::kStatus, 0b1010);  // it burns for heating
            s.set_value(link::data_id::kModulation, 0x2D00);
            link::set_max_modulation(s.fixture().link, 50, true);
        });
        links.run(5 * kMinuteMs);
        CHECK(links.agree());
        links.both([](Simulation& s) { s.set_value(link::data_id::kModulation, 0x8300); });
        links.run(5 * kMinuteMs);
        CHECK(ignores_limit(links.original()));
        CHECK_FALSE(ignores_limit(links.fixed()));
        links.both([](Simulation& s) {
            s.set_value(link::data_id::kModulation, 0x2D00);
            s.fixture().link.health.set_modulation_limit_ignored(false);  // "reset"
        });
        links.run(5 * kMinuteMs);
        CHECK(links.agree());
    }
}

bool requests_heat(Simulation& simulation) {
    const Fixture& fixture = simulation.fixture();
    return link::grant(fixture.control.request().wishes, fixture.link.boiler,
                       fixture.link.presence.is_lost(fixture.now_ms))
        .heating;
}

TEST_CASE("B83: no request for heat after 49.7 days of silence") {
    for (Deviations fixes : alone_and_with_all(&Deviations::lost_until_answered)) {
        Deviations original = kOriginal;
        original.wrap_safe_timers = true;  // otherwise the link stops at the same moment
        fixes.wrap_safe_timers = true;
        Simulation as_before({.peer = Peer::BoilerSilent, .deviations = original});
        Simulation fixed({.peer = Peer::BoilerSilent, .deviations = fixes});
        for (Simulation* const simulation : {&as_before, &fixed}) {
            simulation->run_until(2 * kMinuteMs);
            CHECK_FALSE(requests_heat(*simulation));
            // 2^32 ms are 49 days, 17 hours, 2 minutes and 47.296 seconds.
            simulation->skip(20 * kDayMs);
            simulation->run_until(3 * kMinuteMs);
            simulation->skip(20 * kDayMs);
            simulation->run_until(4 * kMinuteMs);
            simulation->skip(0U - 40 * kDayMs - 4 * 60'000);
            simulation->run_until(4 * kMinuteMs + 30'000);
        }
        CHECK(requests_heat(as_before));
        CHECK_FALSE(requests_heat(fixed));
        for (Simulation* const simulation : {&as_before, &fixed}) {
            simulation->run_until(6 * kMinuteMs);
            CHECK_FALSE(requests_heat(*simulation));
            simulation->set_peer(Peer::Answering);
            simulation->run_until(7 * kMinuteMs);
            CHECK(requests_heat(*simulation));
        }
    }
}

std::vector<std::pair<std::uint64_t, std::uint32_t>> words_until(Simulation& simulation, std::uint64_t end_ms) {
    std::vector<std::pair<std::uint64_t, std::uint32_t>> words;
    while (const std::optional<std::uint64_t> time_ms = simulation.step(end_ms)) {
        if (simulation.sent().has_value()) {
            words.emplace_back(*time_ms, *simulation.sent());
        }
    }
    return words;
}

TEST_CASE("B01: the counter wrap cannot be seen on the line, whatever the start time and the answer time") {
    for (const std::uint64_t answer_after_ms :
         std::array<std::uint64_t, 9>{30, 50, 100, 150, 239, 300, 500, 700, 900}) {
        Simulation away({.first_pass_ms = 1000, .answer_after_ms = answer_after_ms, .deviations = {}});
        const auto expected = words_until(away, 20'000);
        for (std::uint32_t before_ms = 10'000; before_ms < 13'300; before_ms += 10) {
            Simulation across({.first_pass_ms = 0U - before_ms, .answer_after_ms = answer_after_ms, .deviations = {}});
            CHECK((words_until(across, 20'000) == expected));
        }
    }
}

TEST_CASE("B01: a pause that ends at exactly 2^32 ms ends") {
    // The word at 10000 is answered at 10100, so the pause ends at 10200. In the original a word whose 2 s end at 0 is
    // waited for without end.
    for (const std::uint32_t before_ms : {10'200U, 12'000U}) {
        Simulation simulation({.first_pass_ms = 0U - before_ms, .answer_after_ms = 100, .deviations = {}});
        const auto words = words_until(simulation, 20'000);
        CHECK(words.size() == 40);
    }
}

}  // namespace
}  // namespace ot3::test
