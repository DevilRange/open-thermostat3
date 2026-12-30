// What ID 56 carries, with the corrections K15 and B82. ID 57: ot_ch_limit_writer_test.cpp.
#include "ot3/ot_setpoint_writers.h"

#include <doctest/doctest.h>

#include <array>
#include <initializer_list>
#include <limits>

#include "original_behaviour.h"
#include "ot3/ot_data_id.h"

namespace ot3::link {
namespace {

using Value = std::optional<std::uint8_t>;

constexpr std::uint32_t kBoostMs = 60'000;
constexpr Deviations kOriginal = test::as_the_original();

Frame dhw_acknowledge() {
    return {.type = MessageType::WriteAck, .data_id = data_id::kDhwSetpoint};
}
Frame dhw_refusal() {
    return {.type = MessageType::DataInvalid, .data_id = data_id::kDhwSetpoint};
}

/// Hot water off, a boost of one minute to 60 degrees, own setpoint 50.
struct BoostTest {
    explicit BoostTest(const Deviations& deviations = {}) : writer(deviations) { boost.start(0, 1, 60.0F); }

    Value next(std::uint32_t now_ms) { return writer.next_value(own_c, boost, boiler, now_ms); }
    [[nodiscard]] bool is_left_out(std::uint32_t now_ms) const {
        return writer.is_left_out(false, boost, boiler, now_ms);
    }

    BoilerModel boiler;
    DhwBoost boost{true};
    DhwSetpointWriter writer;
    float own_c = 50.0F;
};

TEST_CASE("a correction is due until it is acknowledged") {
    Correction correction;
    CHECK_FALSE(correction.is_due());
    correction.on_written();
    correction.on_result(false);
    CHECK_FALSE(correction.is_due());
    correction.request();
    correction.on_result(true);  // of the word before, with the wrong value
    CHECK(correction.is_due());
    correction.on_written();
    CHECK(correction.is_due());
    correction.on_result(true);
    CHECK_FALSE(correction.is_due());
}

TEST_CASE("a correction is given up after three attempts that the boiler has heard") {
    Correction correction;
    correction.request();
    for (int i = 0; i < 3; ++i) {
        for (int lost = 0; lost < 100; ++lost) {
            correction.on_new_word();
            correction.on_written();
        }
        CHECK(correction.is_due());
        correction.on_result(false);
        correction.on_result(false);  // the same word again
        correction.on_written();
        correction.on_new_word();  // a word that carries something else
        correction.on_result(false);
        CHECK(correction.is_due() == (i < 2));
    }
}

TEST_CASE("ID 56: the own setpoint, or that of a boost, or nothing to write") {
    BoostTest test;
    CHECK(test.next(0) == Value(60));
    CHECK(test.next(kBoostMs) == Value(50));
    test.boiler.dhw_setpoint_writable = false;
    CHECK(test.next(0) == Value());
}

TEST_CASE("K15: ID 56 is left out while hot water is off") {
    const BoilerModel boiler;
    const DhwBoost no_boost(true);
    DhwSetpointWriter ours(Deviations{});
    CHECK_FALSE(ours.is_left_out(false, no_boost, boiler, 0));  // once after the start, see below
    CHECK(ours.next_value(50.0F, no_boost, boiler, 0) == Value(50));
    ours.on_answer(dhw_acknowledge());
    CHECK(ours.is_left_out(false, no_boost, boiler, 0));
    CHECK_FALSE(ours.is_left_out(true, no_boost, boiler, 0));
    CHECK_FALSE(DhwSetpointWriter(kOriginal).is_left_out(false, no_boost, boiler, 0));
}

TEST_CASE("K15: nothing to take back if the own setpoint reaches that of the boost") {
    BoostTest test;
    CHECK(test.next(0) == Value(60));
    test.own_c = 60.0F;
    CHECK(test.next(1000) == Value(60));
    CHECK_FALSE(test.is_left_out(kBoostMs));  // the boiler may not have heard it
    test.writer.on_answer(dhw_acknowledge());
    CHECK(test.is_left_out(kBoostMs));
}

TEST_CASE("K15: after a start the own setpoint is written until it is acknowledged, or refused three times") {
    const BoilerModel boiler;
    const DhwBoost no_boost(true);
    DhwSetpointWriter acknowledged(Deviations{});
    acknowledged.on_answer(dhw_acknowledge());  // of a word from before the restart
    CHECK_FALSE(acknowledged.is_left_out(false, no_boost, boiler, 0));
    DhwSetpointWriter refused(Deviations{});
    for (int i = 0; i < 3; ++i) {
        CHECK_FALSE(refused.is_left_out(false, no_boost, boiler, 0));
        CHECK(refused.next_value(50.0F, no_boost, boiler, 0) == Value(50));
        refused.on_answer(dhw_refusal());
    }
    CHECK(refused.is_left_out(false, no_boost, boiler, 0));
}

TEST_CASE("K15: after a boost the own setpoint is written until it is acknowledged") {
    BoostTest test;
    CHECK_FALSE(test.is_left_out(0));
    CHECK(test.next(0) == Value(60));
    test.writer.on_answer(dhw_acknowledge());
    CHECK_FALSE(test.is_left_out(kBoostMs));
    CHECK(test.next(kBoostMs) == Value(50));
    CHECK_FALSE(test.is_left_out(kBoostMs));
    test.writer.on_answer({.type = MessageType::WriteAck, .data_id = data_id::kFlowSetpoint});
    CHECK_FALSE(test.is_left_out(kBoostMs));
    test.writer.on_answer(dhw_refusal());
    CHECK_FALSE(test.is_left_out(kBoostMs));
    CHECK(test.next(kBoostMs) == Value(50));
    test.writer.on_answer(dhw_acknowledge());
    CHECK(test.is_left_out(kBoostMs));
}

TEST_CASE("K15: after a second boost the own setpoint is written again") {
    BoostTest test;
    for (const std::uint32_t start_ms : {0U, kBoostMs}) {
        const std::uint32_t end_ms = start_ms + kBoostMs;
        test.boost.start(start_ms, 1, 60.0F);
        CHECK(test.next(start_ms) == Value(60));
        test.writer.on_answer(dhw_acknowledge());
        CHECK_FALSE(test.is_left_out(end_ms));
        CHECK(test.next(end_ms) == Value(50));
        test.writer.on_answer(dhw_acknowledge());
        CHECK(test.is_left_out(end_ms));
    }
}

TEST_CASE("K15: after a boost the own setpoint is given up after three attempts, whether refused or ignored") {
    BoostTest test;
    (void)test.next(0);
    for (int i = 0; i < 100; ++i) {
        CHECK(test.next(kBoostMs) == Value(50));  // nobody hears it
        test.writer.on_ignored(data_id::kMaxChSetpoint);
    }
    for (int i = 0; i < 3; ++i) {
        CHECK_FALSE(test.is_left_out(kBoostMs));
        (void)test.next(kBoostMs);
        if (i == 0) {
            test.writer.on_answer(dhw_refusal());
        } else {
            test.writer.on_ignored(data_id::kDhwSetpoint);
        }
    }
    CHECK(test.is_left_out(kBoostMs));
}

TEST_CASE("K15: a refused read is no attempt to write") {
    BoostTest test;
    (void)test.next(0);
    for (int i = 0; i < 4; ++i) {
        test.boiler.dhw_setpoint_writable = true;
        CHECK_FALSE(test.is_left_out(kBoostMs));
        CHECK(test.next(kBoostMs) == Value(50));  // nobody hears it
        test.boiler.dhw_setpoint_writable = false;
        CHECK(test.next(kBoostMs) == Value());
        test.writer.on_answer(dhw_refusal());
    }
}

TEST_CASE("K15: nothing to take back if no boost value was written, or it was the own one, or it cannot be written") {
    BoostTest not_written;
    (void)not_written.writer.next_value(50.0F, DhwBoost(true), not_written.boiler, 0);
    not_written.writer.on_answer(dhw_acknowledge());
    CHECK(not_written.is_left_out(kBoostMs));

    BoostTest same_value;
    same_value.own_c = 60.0F;
    CHECK(same_value.next(0) == Value(60));
    same_value.writer.on_answer(dhw_acknowledge());
    CHECK(same_value.is_left_out(kBoostMs));

    BoostTest not_writable;
    (void)not_writable.next(0);
    not_writable.boiler.dhw_setpoint_writable = false;
    CHECK(not_writable.is_left_out(kBoostMs));
}

TEST_CASE("B82: a boost never lowers the setpoint") {
    BoostTest ours;
    BoostTest original(kOriginal);
    ours.own_c = 65.0F;
    original.own_c = 65.0F;
    CHECK(ours.next(0) == Value(65));
    ours.writer.on_answer(dhw_acknowledge());
    CHECK(ours.is_left_out(kBoostMs));
    CHECK(original.next(0) == Value(60));
    for (const float impossible_c : {std::numeric_limits<float>::quiet_NaN(), -5.0F}) {
        ours.own_c = impossible_c;
        original.own_c = impossible_c;
        CHECK(ours.next(0) == Value(60));
        CHECK(original.next(0) == Value(60));
    }
}

TEST_CASE("B146: own setpoint and boost are sent within the range of the boiler") {
    struct Row {
        float own_c;
        float boost_c;  // 0: none
        int sent_c;
    };
    constexpr std::array<Row, 9> kRows = {{{50.0F, 0.0F, 50},
                                           {30.0F, 0.0F, 40},
                                           {39.9F, 0.0F, 40},
                                           {80.0F, 0.0F, 55},
                                           {-5.0F, 0.0F, 40},
                                           {std::numeric_limits<float>::quiet_NaN(), 0.0F, 40},
                                           {50.0F, 60.0F, 55},
                                           {65.0F, 60.0F, 55},
                                           {30.0F, 35.0F, 40}}};
    BoilerModel boiler;
    boiler.dhw_range_is_known = true;
    boiler.dhw_lower_c = 40;
    boiler.dhw_upper_c = 55;
    for (const Row& row : kRows) {
        for (const Deviations& deviations : {Deviations{}, test::only(&Deviations::dhw_setpoint_within_range)}) {
            CAPTURE(row.sent_c);
            DhwSetpointWriter writer(deviations);
            DhwBoost boost(true);
            if (row.boost_c > 0.0F) {
                boost.start(0, 1, row.boost_c);
            }
            CHECK(writer.next_value(row.own_c, boost, boiler, 0) == Value(row.sent_c));
        }
    }
    boiler.dhw_range_is_known = false;
    DhwSetpointWriter writer(Deviations{});
    CHECK(writer.next_value(80.0F, DhwBoost(true), boiler, 0) == Value(80));
}

}  // namespace
}  // namespace ot3::link
