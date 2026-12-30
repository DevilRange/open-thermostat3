// F05, burner protection: while it is off, everything is as without it, also after it was on (test plan, no. 1). Two
// copies of the core get the same input; only in the second one the protection is switched on now and then.
#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <random>
#include <vector>

#include "burner_rig.h"
#include "control_rig.h"
#include "ot3/ot_frame.h"
#include "stm32_bytes.h"
#include "thermostat_core.h"

namespace {

using namespace ot3;
using namespace ot3::test;
using control::Algorithm;
using control::AsideCase;

constexpr std::uint32_t kStepMs = 1000;

/// An answer of the boiler with its parity bit.
std::uint32_t answer_word(link::MessageType type, std::uint8_t id, std::uint16_t data) {
    const std::uint32_t word = static_cast<std::uint32_t>(type) << 28U | std::uint32_t{id} << 16U | data;
    return link::has_good_parity(word) ? word : word | 0x8000'0000U;
}

/// One copy of the core and what it needs.
struct Copy {
    explicit Copy(std::uint32_t start_ms) : core({}, {}, start_ms, builtin, hybrid) {}

    void step(CoreInput input, std::uint8_t burner_protection) {
        input.settings.heating.burner_protection.level = burner_protection;
        input.settings_changed = input.settings_changed || burner_protection != level;
        level = burner_protection;
        words.clear();
        core.step(input, words);
    }
    [[nodiscard]] const control::Controller& controller() const { return core.boiler().controller(); }

    FakeBuiltin builtin;
    FakeHybrid hybrid;
    ThermostatCore core;
    std::vector<std::uint8_t> words;
    std::uint8_t level = 0;
};

/// The same recorded life for both copies: a room that drifts around its target, a boiler that burns and pauses as it
/// likes, taps, and settings that change.
class Life {
public:
    Life(std::uint32_t seed, std::uint32_t start_ms) : random_(seed) {
        input_.now_ms = start_ms;
        input_.settings.sensors.room_source = control::RoomSource::Pushed;
        input_.settings.heating.mode = control::HeatingMode::Heat;
        input_.settings.heating.room_setpoint_c = 21.0F;
        input_.settings.hot_water.legionella_boost = true;
        input_.settings.hot_water.legionella_weekday = 1;
        input_.settings_changed = true;
    }

    const CoreInput& next() {
        input_.now_ms += kStepMs;
        ++second_;  // Monday, from midnight
        input_.time = {
            .valid = true, .weekday = 1, .hour = static_cast<std::uint8_t>(second_ / 3600), .day_of_year = 5};
        input_.settings_changed = false;
        move_room();
        if (one_in(3000)) {
            change_settings();
        }
        flame_ = one_in(flame_ ? 200 : 400) ? !flame_ : flame_;
        tap_ = one_in(tap_ ? 40 : 2000) ? !tap_ : tap_;
        fault_ = one_in(fault_ ? 60 : 20'000) ? !fault_ : fault_;
        bytes_ = Stm32Bytes::answer(answer(), link::answer_status::kSuccess);
        input_.from_stm32 = bytes_;
        return input_;
    }
    [[nodiscard]] std::uint32_t now_ms() const { return input_.now_ms; }
    [[nodiscard]] bool flame() const { return flame_ && !tap_; }
    [[nodiscard]] float hybrid_flow_c() const { return hybrid_flow_c_; }
    [[nodiscard]] bool one_in(std::uint32_t count) { return random_() % count == 0; }
    [[nodiscard]] std::uint32_t number(std::uint32_t below) { return static_cast<std::uint32_t>(random_() % below); }

private:
    float between(float lowest, float highest) {
        return lowest + (highest - lowest) * static_cast<float>(number(1001)) / 1000.0F;
    }
    void move_room() {
        const float target_c = input_.settings.heating.room_setpoint_c;
        room_c_ += between(-0.01F, 0.01F) + (target_c - room_c_) * 0.002F;
        input_.pushed_room_c = room_c_;
    }
    void change_settings() {
        control::HeatingSettings& heating = input_.settings.heating;
        input_.settings_changed = true;
        switch (number(6)) {
            case 0:
                heating.algorithm = static_cast<Algorithm>(number(4));
                break;
            case 1:
                heating.room_setpoint_c = 19.0F + static_cast<float>(number(40)) / 10.0F;
                break;
            case 2:
                heating.pid_floor_c = one_in(3) ? 0.0F : between(30.0F, 50.0F);
                break;
            case 3:
                heating.ch_min_c = one_in(2) ? 0.0F : between(30.0F, 45.0F);
                break;
            case 4:
                heating.ch_max_c = between(45.0F, 70.0F);
                break;
            default:
                hybrid_flow_c_ = one_in(3) ? kIdleFlowC : between(25.0F, 60.0F);
                break;
        }
    }
    std::uint32_t answer() {
        constexpr std::array<std::uint8_t, 6> kOthers = {25, 28, 17, 26, 57, 5};
        if (one_in(3)) {
            const std::uint8_t id = kOthers.at(number(kOthers.size()));
            return answer_word(link::MessageType::ReadAck, id, static_cast<std::uint16_t>(random_() % 0x5000));
        }
        const unsigned status =
            (fault_ ? 1U : 0U) | (flame_ && !tap_ ? 2U : 0U) | (tap_ ? 4U : 0U) | (flame_ || tap_ ? 8U : 0U);
        return answer_word(link::MessageType::ReadAck, 0, static_cast<std::uint16_t>(0x0300U | status));
    }

    std::mt19937 random_;
    CoreInput input_;
    std::uint32_t second_ = 0;
    std::vector<std::uint8_t> bytes_;
    float room_c_ = 20.9F;
    float hybrid_flow_c_ = kIdleFlowC;
    bool flame_ = false;
    bool tap_ = false;
    bool fault_ = false;
};

/// The words in the bytes for the STM32, without the first one of the start.
std::vector<std::uint32_t> words_in(const std::vector<std::uint8_t>& bytes) {
    constexpr std::size_t kWordAt = 3;  // after the start byte and the two nibbles of the message
    constexpr std::size_t kNibbles = 8;
    std::vector<std::uint32_t> words;
    for (auto start = bytes.begin(); start != bytes.end();) {
        const auto stop = std::find(start, bytes.end(), link::kFrameStop);
        REQUIRE(stop != bytes.end());
        if (static_cast<std::size_t>(stop - start) > kWordAt + kNibbles) {
            std::uint32_t word = 0;
            for (std::size_t byte = 0; byte < 4; ++byte) {
                const auto at = start + static_cast<std::ptrdiff_t>(kWordAt + 2 * byte);
                word |= (std::uint32_t{*at} << 4U | *(at + 1)) << (8U * byte);
            }
            words.push_back(word);
        }
        start = stop + 1;
    }
    return words;
}

/// What holding heat back may change in the words: the request for heating (bit 8 of ID 0), the setpoint of ID 1 and
/// their parity.
std::uint32_t without_heating(std::uint32_t word) {
    const std::uint8_t id = link::parse_word(word).data_id;
    if (id == 0) {
        return word & ~0x8000'0100U;
    }
    return id == 1 ? word & 0x7FFF'0000U : word;
}

/// A display part whose list and hours are full.
control::BurnerDiary full_diary() {
    BurnerRig rig;
    rig.earn_margin();
    for (int second = 0; second < 26 * 3600; ++second) {
        if (second % 300 == 0) {
            rig.ask_for_nothing();
        } else {
            rig.ask_for(second % 300 < 100 ? 38.0F : 50.0F);
        }
        (void)rig.step();
    }
    const control::BurnerReport report = rig.diary.report();
    REQUIRE(last_pauses(report).size() == control::BurnerReport::kMostPauses);
    REQUIRE(report.day.hours == 24);
    REQUIRE(report.day.pauses == 24 * 12);
    return rig.diary;
}

TEST_CASE("F05: a display part that is missing or full changes no decision and no word") {
    int held_passes = 0;
    for (std::uint32_t seed = 21; seed <= 26; ++seed) {
        Life life(seed, seed * 1000);
        Copy usual(seed * 1000);
        Copy without(seed * 1000);
        Copy full(seed * 1000);
        control::BurnerDiary diary = full_diary();
        without.core.boiler().use_burner_diary(nullptr);
        full.core.boiler().use_burner_diary(&diary);
        std::uint8_t level = 2;
        for (int second = 0; second < 40'000; ++second) {
            level = life.one_in(2000) ? static_cast<std::uint8_t>(life.number(4)) : level;
            const CoreInput& input = life.next();
            for (Copy* const copy : {&usual, &without, &full}) {
                copy->hybrid.flow_c = life.hybrid_flow_c();
                copy->step(input, level);
            }
            held_passes += usual.controller().burner_protection().is_held_back ? 1 : 0;
            for (const Copy* const other : {&without, &full}) {
                REQUIRE(std::bit_cast<std::uint32_t>(usual.controller().flow_setpoint()) ==
                        std::bit_cast<std::uint32_t>(other->controller().flow_setpoint()));
                REQUIRE(usual.words == other->words);
            }
        }
        CHECK_FALSE(without.controller().burner_protection().is_on);
        CHECK(without.controller().burner_report().phase == control::BurnerPhase::Ready);
    }
    CHECK(held_passes >= 5000);
}

/// The original and a copy in which F05 is switched on and off, also in the middle of a burn, a rest and a wait.
class Twins {
public:
    explicit Twins(std::uint32_t seed)
        : life_(seed, 0U - 3'000'000U * seed), original_(life_.now_ms()), switched_(life_.now_ms()) {}

    struct Counts {
        int off_in_burn = 0;
        int off_in_rest = 0;
        int off_in_wait = 0;
        int held = 0;
        int off = 0;
        int held_in_boost = 0;  // also in the weekly run against legionella, which is one
    };

    void pass(Counts& counts) {
        const control::ProtectionState before = switched_.controller().burner_protection();
        const bool was_burning = life_.flame() && switched_.controller().flow_setpoint() > kIdleFlowC;
        const std::uint8_t level_before = level_;
        if (life_.one_in(level_ == 0 ? 600 : 8000) ||
            (before.is_held_back && life_.one_in(before.notes.resting ? 8000 : 30))) {
            level_ = level_ == 0 ? static_cast<std::uint8_t>(1 + life_.number(3)) : std::uint8_t{0};
        }
        const CoreInput& input = life_.next();
        const bool starts_boost = life_.one_in(10'000);
        for (Copy* const copy : {&original_, &switched_}) {
            copy->hybrid.flow_c = life_.hybrid_flow_c();
            if (starts_boost) {
                copy->core.boiler().start_boost(input.now_ms, 30, 58.0F);
            }
            copy->step(input, copy == &switched_ ? level_ : std::uint8_t{0});
        }
        compare_control(input.settings.heating.algorithm);
        compare_words(level_ == 0 && level_before == 0);

        const bool held = switched_.controller().burner_protection().is_held_back;
        counts.held += held ? 1 : 0;
        counts.off += level_ == 0 ? 1 : 0;
        counts.held_in_boost += held && switched_.core.boiler().link().dhw_boost.is_active(input.now_ms) ? 1 : 0;
        if (level_ == 0 && level_before != 0) {
            counts.off_in_burn += was_burning ? 1 : 0;
            counts.off_in_rest += before.is_held_back && before.notes.resting ? 1 : 0;
            counts.off_in_wait += before.is_held_back && !before.notes.resting ? 1 : 0;
        }
    }

private:
    void compare_control(Algorithm algorithm) const {
        const control::Controller& one = original_.controller();
        const control::Controller& other = switched_.controller();
        const bool held = other.burner_protection().is_held_back;
        REQUIRE(other.burner_protection().is_on == (level_ != 0));
        REQUIRE_FALSE(one.burner_protection().is_on);
        REQUIRE(std::bit_cast<std::uint32_t>(original_.core.kept().rtc_integral) ==
                std::bit_cast<std::uint32_t>(switched_.core.kept().rtc_integral));
        REQUIRE(original_.core.kept().retained_integral == switched_.core.kept().retained_integral);
        REQUIRE(std::bit_cast<std::uint32_t>(other.flow_setpoint()) ==
                std::bit_cast<std::uint32_t>(held ? kIdleFlowC : one.flow_setpoint()));
        REQUIRE((!held || (level_ != 0 && one.flow_setpoint() > kIdleFlowC && algorithm != Algorithm::Hybrid)));
    }
    void compare_words(bool must_be_equal) const {
        if (must_be_equal) {
            REQUIRE(original_.words == switched_.words);
            return;
        }
        const std::vector<std::uint32_t> one = words_in(original_.words);
        const std::vector<std::uint32_t> other = words_in(switched_.words);
        REQUIRE(one.size() == other.size());
        for (std::size_t index = 0; index < one.size(); ++index) {
            REQUIRE(without_heating(one[index]) == without_heating(other[index]));
        }
    }

    Life life_;
    Copy original_;
    Copy switched_;
    std::uint8_t level_ = 0;
};

TEST_CASE("F05 off is the original, also after it was on in the middle of a burn, a rest and a wait") {
    Twins::Counts counts;
    for (std::uint32_t seed = 1; seed <= 16; ++seed) {  // the counter wraps in each life at another moment
        CAPTURE(seed);
        Twins twins(seed);
        for (int second = 0; second < 60'000; ++second) {
            CAPTURE(second);
            twins.pass(counts);
        }
    }
    CHECK(counts.off_in_burn >= 10);
    CHECK(counts.off_in_rest >= 10);
    CHECK(counts.off_in_wait >= 10);
    CHECK(counts.held >= 10'000);
    CHECK(counts.off >= 100'000);
    CHECK(counts.held_in_boost >= 1000);
}

}  // namespace
