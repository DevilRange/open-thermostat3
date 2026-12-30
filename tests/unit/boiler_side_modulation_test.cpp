// The modulation limit (ID 14) between the user's settings and Hybrid, which holds it at 0 for a while (spec 04b, 4.4
// and 4.5).
#include <doctest/doctest.h>

#include <cstdint>
#include <optional>

#include "boiler_side_task.h"
#include "ot3/hybrid_low_power.h"
#include "ot3/ot_data_id.h"
#include "ot3/ot_frame.h"

namespace ot3 {
namespace {

using hybrid::ModulationLimit;
using link::MessageType;
using test::Task;

constexpr ModulationLimit kHeldAtZero{.max_percent = 0, .always_sent = true};

ModulationLimit limit_in_link(const Task& task) {
    const link::LinkSettings& settings = task.side.link().settings;
    return {.max_percent = settings.max_modulation_percent, .always_sent = settings.repeat_max_modulation};
}

/// Runs for a while with a boiler that answers. Returns how many words with ID 14 went out; each has to carry
/// `percent`.
int count_limit_words(Task& task, std::uint8_t percent, int passes = 1000) {
    int words = 0;
    for (int i = 0; i < passes; ++i) {
        const auto sent = task.pass().link.sent;
        const link::Frame frame = link::parse_word(sent.has_value() ? sent->word : 0);
        if (frame.data_id == link::data_id::kMaxModulation) {
            ++words;
            CHECK(link::high_byte(frame.data) == percent);
        }
        (void)task.answer(MessageType::WriteAck, frame.data_id, frame.data);
    }
    return words;
}

/// A boiler that does not burn.
hybrid::CalibrationInput input_at(std::uint32_t now_ms, bool link_lost) {
    return {.now_ms = now_ms,
            .flow_c = 0.0F,
            .modulation_percent = 0.0F,
            .flame = false,
            .ch_active = false,
            .hot_water_active = false,
            .link_lost = link_lost};
}

/// Hybrid as the application connects it: a changed setting goes to LowPower once.
class LowPowerPort final : public control::HybridPort {
public:
    explicit LowPowerPort(const hybrid::HybridDeviations& deviations) : low_power_(deviations) {}

    void start(std::uint32_t now_ms) { CHECK(low_power_.start_calibration(input_at(now_ms, false), false, limit_)); }
    void cancel() { low_power_.cancel_calibration(limit_); }

    [[nodiscard]] bool calibrating(std::uint32_t now_ms, bool link_lost) override {
        return low_power_.step_calibration(input_at(now_ms, link_lost), limit_) == hybrid::CalibrationStep::Running;
    }
    [[nodiscard]] bool calibration_active() const override { return low_power_.calibrating(); }
    [[nodiscard]] float calibration_flow() const override { return low_power_.calibration_flow_c({}); }
    [[nodiscard]] ModulationLimit modulation_limit(const ModulationLimit& wanted) override {
        if (wanted != stored_) {
            stored_ = wanted;
            low_power_.change_limit(wanted, limit_);
        }
        return limit_;
    }
    [[nodiscard]] float flow_setpoint(const control::HybridRequest& /*request*/) override { return kIdleFlowC; }
    [[nodiscard]] bool uses_outside() const override { return false; }
    [[nodiscard]] bool heating_limited() const override { return false; }
    [[nodiscard]] float trim() const override { return 0.0F; }
    void restore_trim(float /*trim_k*/) override {}

private:
    hybrid::LowPower low_power_;
    ModulationLimit stored_;
    ModulationLimit limit_;
};

TEST_CASE("modulation limit: while Hybrid holds it 0 goes out again and again, afterwards the user's three times") {
    Task task;
    task.orders.boiler.max_modulation_percent = 40;
    CHECK(count_limit_words(task, 40) == 3);
    task.hybrid.held_limit = kHeldAtZero;
    CHECK(count_limit_words(task, 0) > 3);
    task.hybrid.held_limit.reset();
    CHECK(count_limit_words(task, 40) == 3);
}

TEST_CASE("modulation limit: a word carries the limit that the control pass just before it has decided") {
    Task task;
    int words = 0;
    for (std::uint8_t percent = 0; percent < 100; ++percent) {
        task.hybrid.limit_from_next_pass = ModulationLimit{.max_percent = percent, .always_sent = true};
        const auto sent = task.pass().link.sent;
        REQUIRE(sent.has_value());
        const link::Frame frame = link::parse_word(sent->word);
        if (frame.data_id == link::data_id::kMaxModulation) {
            ++words;
            CHECK(link::high_byte(frame.data) == percent);
        }
        (void)task.answer(MessageType::WriteAck, frame.data_id, frame.data);
    }
    CHECK(words > 0);
}

TEST_CASE("modulation limit: a changed setting neither ends the hold nor sends the limit once more") {
    Task task;
    task.orders.boiler.max_modulation_percent = 40;
    CHECK(count_limit_words(task, 40) == 3);
    task.orders.hot_water.setpoint_c = 45.0F;
    task.change_settings();
    CHECK(count_limit_words(task, 40) == 0);

    task.hybrid.held_limit = kHeldAtZero;
    (void)task.pass();
    task.orders.boiler.max_modulation_percent = 60;
    task.change_settings();
    CHECK(count_limit_words(task, 0) > 3);
    task.hybrid.held_limit.reset();
    CHECK(count_limit_words(task, 60) == 3);
}

TEST_CASE("modulation limit: what the user starts or cancels between two control passes acts at once") {
    constexpr std::uint32_t kBetweenPassesMs = 250;
    Task task;
    (void)task.pass();
    task.hybrid.held_limit = kHeldAtZero;
    (void)task.pass(kBetweenPassesMs);
    CHECK(limit_in_link(task) == kHeldAtZero);

    // The boiler runs at 60 %. As soon as the hold is over that is allowed again, also for the health check.
    (void)task.answer(MessageType::ReadAck, link::data_id::kStatus, 0x000A);
    (void)task.answer(MessageType::ReadAck, link::data_id::kModulation, 0x3C00);
    task.hybrid.calibration = true;
    (void)task.pass();
    task.hybrid.calibration = false;
    task.hybrid.held_limit.reset();
    (void)task.pass();
    CHECK(limit_in_link(task) == ModulationLimit{});
    CHECK(task.side.link().health.counters().modulation_ignored_count == 0);
}

TEST_CASE("B77f: a setting that is stored during a calibration acts after it, in the original it ends the 0") {
    for (const bool waits : {true, false}) {
        CAPTURE(waits);
        hybrid::HybridDeviations deviations;
        deviations.new_limit_waits = waits;
        LowPowerPort hybrid(deviations);
        Task task;
        const auto pass = [&](std::uint32_t step_ms = 1000) {
            task.now_ms += step_ms;
            (void)task.side.pass(task.now_ms, task.orders, task.time, hybrid);
        };
        pass();
        hybrid.start(task.now_ms);
        pass();
        CHECK(limit_in_link(task) == kHeldAtZero);
        CHECK(task.side.controller().flow_setpoint() == 65.0F);

        task.change_settings();  // but not the limit
        pass();
        CHECK(limit_in_link(task) == kHeldAtZero);
        task.orders.boiler.max_modulation_percent = 70;
        task.change_settings();
        pass();
        CHECK(limit_in_link(task) == (waits ? kHeldAtZero : ModulationLimit{.max_percent = 70}));

        hybrid.cancel();
        pass(250);
        CHECK(limit_in_link(task) == ModulationLimit{.max_percent = waits ? std::uint8_t{70} : std::uint8_t{100}});
    }
}

TEST_CASE("modulation limit: whether the boiler ignores it can also come from the calibration, and be forgotten") {
    Task task;
    const link::HealthCounters& counters = task.side.link().health.counters();
    task.side.set_modulation_limit_ignored(true);
    CHECK(counters.modulation_limit_ignored);
    (void)count_limit_words(task, 100, 10);
    CHECK(counters.modulation_limit_ignored);

    task.side.set_modulation_limit_ignored(false);
    CHECK_FALSE(counters.modulation_limit_ignored);
}

}  // namespace
}  // namespace ot3
