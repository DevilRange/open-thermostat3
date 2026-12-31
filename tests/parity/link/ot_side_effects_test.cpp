// Decision 0006 for the link alone: each fix may change something only under its
// condition. Two simulations get the same random input, one with the fixes off, one with them on. Until a condition
// has been true, both have to do exactly the same.
#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <functional>
#include <initializer_list>
#include <random>
#include <span>

#include "ot_conditions.h"
#include "ot_simulation.h"

namespace ot3::test {
namespace {

constexpr std::uint64_t kMinuteMs = 60'000;
constexpr std::uint64_t kHourMs = 60 * kMinuteMs;

struct Fix {
    std::string number;
    bool Deviations::* flag;
    bool Conditions::* condition;
    /// False if only a run of weeks can fulfil the condition, or nothing (B11), or if the fix changes only a finding
    /// that is not compared here (B108). ot_fix_conditions_test.cpp has those of weeks and B108.
    bool happens_within_hours;
};

const std::array<Fix, 14> kFixes = {{
    {"B01", &Deviations::wrap_safe_timers, &Conditions::wrap_is_near, true},
    {"B07", &Deviations::boost_ends_for_good, &Conditions::boost_is_over_for_long, false},
    {"B10", &Deviations::no_quarantine_for_steady_values, &Conditions::steady_value_blocked, true},
    {"B11", &Deviations::boiler_zero_is_a_value, &Conditions::never, false},
    {"B13", &Deviations::works_without_room_value, &Conditions::no_room_value_yet, true},
    {"B17", &Deviations::ch_max_10_is_none, &Conditions::low_ch_limit, true},
    {"B18", &Deviations::no_dhw_setpoint_while_off, &Conditions::dhw_is_off, true},
    {"B79", &Deviations::restore_ch_limit, &Conditions::ch_limit_was_removed, true},
    {"B80", &Deviations::invalid_data_is_no_value, &Conditions::value_was_invalid, true},
    {"B82", &Deviations::boost_never_lowers, &Conditions::boost_is_lower, true},
    {"B108", &Deviations::impossible_modulation_proves_nothing, &Conditions::impossible_modulation, false},
    {"B145", &Deviations::modulation_limit_counts_if_heard, &Conditions::limit_was_not_heard, true},
    {"B146", &Deviations::dhw_setpoint_within_range, &Conditions::dhw_range_matters, true},
    {"B83", &Deviations::lost_until_answered, &Conditions::silent_for_49_days, false},
}};

TEST_CASE("side effects: every fix is in the table, except the log text (B81)") {
    constexpr std::size_t kOnlyInTheControl = 31;
    CHECK(sizeof(Deviations) == kFixes.size() + 1 + kOnlyInTheControl);
    CHECK_FALSE(kOriginal.full_log_words);
    CHECK(Deviations{}.full_log_words);
    for (const Fix& fix : kFixes) {
        CHECK_FALSE(kOriginal.*fix.flag);
        CHECK(Deviations{}.*fix.flag);
    }
}

struct Incident {
    std::uint64_t time_ms;
    std::function<void(Simulation&)> happen;
};

class Random {
public:
    explicit Random(std::uint32_t seed) : engine_(seed) {}
    std::uint32_t below(std::uint32_t end) { return static_cast<std::uint32_t>(engine_() % end); }
    template <typename Value>
    Value one_of(std::initializer_list<Value> values) {
        return *(values.begin() + below(static_cast<std::uint32_t>(values.size())));
    }

private:
    std::mt19937 engine_;
};

using Happening = std::function<void(Simulation&)>;

Happening random_link_change(Random& random) {
    const auto id = random.one_of<std::uint8_t>({17, 18, 25, 26, 27, 28, 33, 56, 57, 116});
    switch (random.below(5)) {
        case 0:
            return [](Simulation& s) { s.set_peer(Peer::BoilerSilent); };
        case 1:
            return [](Simulation& s) { s.set_peer(Peer::Stm32Silent); };
        case 2:
            return [id](Simulation& s) { s.refuse(id, link::MessageType::UnknownDataId); };
        case 3:
            return [id](Simulation& s) { s.refuse(id, link::MessageType::DataInvalid); };
        default:
            return [id](Simulation& s) {
                s.set_peer(Peer::Answering);
                s.accept(id);
            };
    }
}

Happening random_boiler_value(Random& random) {
    const auto status = static_cast<std::uint16_t>(random.below(16));
    const auto temperature = static_cast<std::uint16_t>(random.below(0x5000));
    const auto limits = random.one_of<std::uint16_t>({0x5014, 0x3C14, 0x5A1E, 0x0505});
    const auto limit = random.one_of<std::uint16_t>({0x5000, 0x3C00, 0x0A00});
    const auto modulation = random.one_of<std::uint16_t>({0x1400, 0x4B00, 0x6400, 0x8300, 0x9600});
    const auto dhw_range = random.one_of<std::uint16_t>({0x461E, 0x371E, 0x5032, 0x0000, 0x5046});
    switch (random.below(7)) {
        case 0:
            return [status](Simulation& s) { s.set_value(link::data_id::kStatus, status); };
        case 1:
            return [temperature](Simulation& s) { s.set_value(link::data_id::kOutsideTemperature, temperature); };
        case 2:
            return [temperature](Simulation& s) { s.set_value(link::data_id::kReturnTemperature, temperature); };
        case 3:
            return [limits](Simulation& s) { s.set_value(link::data_id::kChBounds, limits); };
        case 4:
            return [modulation](Simulation& s) { s.set_value(link::data_id::kModulation, modulation); };
        case 5:
            return [dhw_range](Simulation& s) { s.set_value(link::data_id::kDhwBounds, dhw_range); };
        default:
            return [limit](Simulation& s) { s.set_value(link::data_id::kMaxChSetpoint, limit); };
    }
}

Happening random_user_action(Random& random) {
    const auto ch_limit_c = random.one_of<std::uint8_t>({0, 10, 45, 50, 60, 90});
    const auto dhw_c = random.one_of<float>({45.0F, 50.0F, 60.0F, 65.0F});
    const auto boost_minutes = static_cast<std::uint16_t>(1 + random.below(60));
    const auto percent = random.one_of<std::uint8_t>({0, 40, 100});
    const bool on = random.below(2) == 0;
    const float room_c = 15.0F + static_cast<float>(random.below(10));
    switch (random.below(7)) {
        case 0:
            return [ch_limit_c](Simulation& s) { s.fixture().link.settings.max_ch_setpoint_c = ch_limit_c; };
        case 1:
            return [dhw_c](Simulation& s) { s.fixture().link.settings.dhw_setpoint_c = dhw_c; };
        case 2:
            return [boost_minutes](Simulation& s) {
                s.fixture().link.dhw_boost.start(s.fixture().now_ms, boost_minutes, 60.0F);
            };
        case 3:
            return [percent, on](Simulation& s) { link::set_max_modulation(s.fixture().link, percent, on); };
        case 4:
            return [on](Simulation& s) { s.fixture().control.inputs.hot_water_enabled = on; };
        case 5:
            return [on](Simulation& s) { s.fixture().control.inputs.mode.cooling = on; };
        default:
            return [room_c, on](Simulation& s) { s.set_room(on ? room_c : std::numeric_limits<float>::quiet_NaN()); };
    }
}

/// The same for the same seed.
std::vector<Incident> random_incidents(Random& random, std::uint64_t duration_ms) {
    constexpr std::uint32_t kLongestQuietMs = 15 * kMinuteMs;
    std::vector<Incident> incidents;
    for (std::uint64_t time_ms = random.below(kLongestQuietMs); time_ms < duration_ms;
         time_ms += random.below(kLongestQuietMs)) {
        const std::uint32_t kind = random.below(3);
        incidents.push_back({time_ms, kind == 0   ? random_link_change(random)
                                      : kind == 1 ? random_boiler_value(random)
                                                  : random_user_action(random)});
    }
    return incidents;
}

SimulationSetup random_setup(Random& random) {
    const std::uint32_t before_wrap_ms = 1 + random.below(3 * kHourMs);
    return {.first_pass_ms = random.below(4) == 0 ? 0U - before_wrap_ms : random.below(1U << 31U),
            .answer_after_ms = 20 + random.below(900),
            .peer = random.below(8) == 0 ? Peer::BoilerSilent : Peer::Answering};
}

/// What a fix may change without changing a word on the line.
/// Leaves out the one bit of B11: it is for the control step, the link itself does nothing with it.
bool have_same_findings(const link::OpenThermLink& a, const link::OpenThermLink& b) {
    const auto is_same = [&a, &b](link::BoilerValue link::BoilerModel::* value) {
        return (a.boiler.*value).state == (b.boiler.*value).state && (a.boiler.*value).value == (b.boiler.*value).value;
    };
    const bool same_values = is_same(&link::BoilerModel::flow_c) && is_same(&link::BoilerModel::return_c) &&
                             is_same(&link::BoilerModel::dhw_c) && is_same(&link::BoilerModel::dhw2_c) &&
                             is_same(&link::BoilerModel::outside_c) && is_same(&link::BoilerModel::pressure_bar);
    return same_values && std::ranges::all_of(link::CapabilityMap::kIds, [&a, &b](std::uint8_t id) {
               return a.capabilities.state(id) == b.capabilities.state(id);
           });
}

struct Outcome {
    std::uint64_t equal_ms = 0;  ///< how long both runs were the same
    bool condition_was_true = false;
    bool differed_after_condition = false;
    bool differed_before_condition = false;
};

/// Runs both and compares every word with its time, and the state of the values.
class Twins {
public:
    Twins(std::uint32_t seed, std::span<const Fix> fixes, std::uint64_t duration_ms)
        : random_(seed), setup_(random_setup(random_)), fixes_(fixes), duration_ms_(duration_ms) {
        incidents_ = random_incidents(random_, duration_ms);
        setup_.deviations = kOriginal;
        original_.emplace(setup_);
        for (const Fix& fix : fixes) {
            setup_.deviations.*fix.flag = true;
        }
        fixed_.emplace(setup_);
        for (Simulation* const simulation : {&*original_, &*fixed_}) {
            simulation->set_value(link::data_id::kChBounds, 0x5014);
            simulation->set_value(link::data_id::kMaxChSetpoint, 0x5000);
            simulation->set_value(link::data_id::kOutsideTemperature, 0x0700);
        }
        if (random_.below(8) == 0) {
            original_->set_room(std::numeric_limits<float>::quiet_NaN());
            fixed_->set_room(std::numeric_limits<float>::quiet_NaN());
        }
    }

    Outcome run() {
        for (const Incident& incident : incidents_) {
            run_until(incident.time_ms);
            incident.happen(*original_);
            incident.happen(*fixed_);
        }
        run_until(duration_ms_);
        const States now = snapshot(original_->fixture());
        if (!outcome_.condition_was_true &&
            !compare_changes(now, snapshot(fixed_->fixture()), json::parse("{}")).empty()) {
            outcome_.differed_before_condition = true;
        }
        return outcome_;
    }

private:
    void run_until(std::uint64_t end_ms) {
        while (!outcome_.differed_after_condition && !outcome_.differed_before_condition) {
            const std::optional<std::uint64_t> time_ms = original_->step(end_ms);
            const std::optional<std::uint64_t> fixed_time_ms = fixed_->step(end_ms);
            note_conditions();
            // Findings last, so it is enough to compare them with each answer.
            const bool is_same = time_ms == fixed_time_ms && original_->sent() == fixed_->sent() &&
                                 original_->original_hangs() == fixed_->original_hangs() &&
                                 (!original_->received().has_value() ||
                                  have_same_findings(original_->fixture().link, fixed_->fixture().link));
            if (!is_same) {
                (outcome_.condition_was_true ? outcome_.differed_after_condition : outcome_.differed_before_condition) =
                    true;
            }
            if (!time_ms.has_value()) {
                return;
            }
            outcome_.equal_ms = outcome_.condition_was_true ? outcome_.equal_ms : *time_ms;
        }
    }

    void note_conditions() {
        conditions_.look_at(*original_);
        for (const Fix& fix : fixes_) {
            outcome_.condition_was_true = outcome_.condition_was_true || conditions_.*fix.condition;
        }
    }

    Random random_;
    SimulationSetup setup_;
    std::span<const Fix> fixes_;
    std::uint64_t duration_ms_;
    std::vector<Incident> incidents_;
    std::optional<Simulation> original_;
    std::optional<Simulation> fixed_;
    Conditions conditions_;
    Outcome outcome_;
};

struct Total {
    std::uint64_t equal_ms = 0;
    int differences = 0;
};

Total run_seeds(std::span<const Fix> fixes, std::uint32_t first_seed, std::uint32_t seeds) {
    Total total;
    for (std::uint32_t seed = first_seed; seed < first_seed + seeds; ++seed) {
        const Outcome outcome = Twins(seed, fixes, 3 * kHourMs).run();
        CAPTURE(seed);
        CHECK_FALSE(outcome.differed_before_condition);
        total.equal_ms += outcome.equal_ms;
        total.differences += outcome.differed_after_condition ? 1 : 0;
    }
    return total;
}

/// The gate runs a quick part. Before a merge: OT3_SIDE_EFFECT_FACTOR=100, best without sanitizers.
std::uint32_t factor() {
    const char* const text = std::getenv("OT3_SIDE_EFFECT_FACTOR");
    return text == nullptr ? 1 : static_cast<std::uint32_t>(std::stoul(text));
}

TEST_CASE("side effects: each fix alone changes nothing until its condition is true") {
    const std::uint32_t seeds = 16 * factor();
    for (const Fix& fix : kFixes) {
        CAPTURE(fix.number);
        const Total total = run_seeds({&fix, 1}, 1, seeds);
        MESSAGE(fix.number, ": ", total.equal_ms / kHourMs, " h the same, then ", total.differences, " of ", seeds,
                " runs differ");
        CHECK(total.equal_ms >= 20 * kHourMs);
        CHECK((total.differences > 0) == fix.happens_within_hours);
    }
}

TEST_CASE("side effects: every pair") {
    const std::uint32_t seeds = 2 * factor();
    std::uint32_t first_seed = 1'000'000;
    for (std::size_t a = 0; a < kFixes.size(); ++a) {
        for (std::size_t b = a + 1; b < kFixes.size(); ++b) {
            const std::array<Fix, 2> pair = {kFixes.at(a), kFixes.at(b)};
            CAPTURE(pair.front().number);
            CAPTURE(pair.back().number);
            (void)run_seeds(pair, first_seed, seeds);
            first_seed += seeds;
        }
    }
}

TEST_CASE("side effects: all fixes together") {
    const std::uint32_t seeds = 48 * factor();
    const Total total = run_seeds(kFixes, 2'000'000, seeds);
    MESSAGE("all: ", total.equal_ms / kHourMs, " h the same, then ", total.differences, " of ", seeds, " runs differ");
    CHECK(total.equal_ms >= 20 * kHourMs);
}

}  // namespace
}  // namespace ot3::test
