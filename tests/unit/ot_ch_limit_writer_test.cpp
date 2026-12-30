// What ID 57 carries: the user's highest flow setpoint, with the corrections B17 and B79 (D4 in the spec).
#include <doctest/doctest.h>

#include <initializer_list>

#include "original_behaviour.h"
#include "ot3/ot_data_id.h"
#include "ot3/ot_setpoint_writers.h"

namespace ot3::link {
namespace {

using Value = std::optional<std::uint8_t>;

constexpr Deviations kOriginal = test::as_the_original();

Frame limit_answer(MessageType type, std::uint8_t limit_c) {
    return {.type = type, .data_id = data_id::kMaxChSetpoint, .data = from_high_byte(limit_c)};
}

/// Goes on to the next write turn and returns what is written there.
Value next_write(ChLimitWriter& writer, std::uint8_t user_limit_c, const BoilerModel& boiler) {
    if (!writer.is_write_turn()) {
        CHECK(writer.next_value(user_limit_c, boiler) == Value());
    }
    return writer.next_value(user_limit_c, boiler);
}

TEST_CASE("ID 57: read and write in turn, written only if the user has set a possible limit") {
    BoilerModel boiler;
    ChLimitWriter writer(Deviations{});
    CHECK_FALSE(writer.is_write_turn());
    CHECK(writer.next_value(60, boiler) == Value());
    CHECK(writer.is_write_turn());
    CHECK(writer.next_value(60, boiler) == Value(60));
    CHECK(writer.next_value(60, boiler) == Value());
    CHECK(next_write(writer, 80, boiler) == Value(80));
    boiler.max_ch_setpoint_writable = false;
    CHECK(next_write(writer, 60, boiler) == Value());

    ChLimitWriter unused(Deviations{});
    boiler.max_ch_setpoint_writable = true;
    CHECK(next_write(unused, 0, boiler) == Value());
    CHECK(next_write(unused, 81, boiler) == Value());
}

TEST_CASE("B17: a limit of 10 or less is none") {
    const BoilerModel boiler;
    ChLimitWriter ours(Deviations{});
    ChLimitWriter original(kOriginal);
    CHECK(next_write(ours, 10, boiler) == Value());
    CHECK(next_write(ours, 11, boiler) == Value(11));
    CHECK(next_write(original, 10, boiler) == Value(10));
    CHECK(next_write(original, 1, boiler) == Value(1));
    CHECK(next_write(original, 0, boiler) == Value());
}

TEST_CASE("D4: when the limit is removed, the boiler gets its own maximum back") {
    BoilerModel boiler;
    boiler.ch_upper_c = 75;
    for (const std::uint8_t no_limit : {std::uint8_t{0}, std::uint8_t{76}}) {
        ChLimitWriter ours(Deviations{});
        ChLimitWriter original(kOriginal);
        CHECK(next_write(ours, 50, boiler) == Value(50));
        CHECK(next_write(original, 50, boiler) == Value(50));
        CHECK(next_write(ours, no_limit, boiler) == Value(75));
        CHECK(next_write(original, no_limit, boiler) == Value());
        ours.on_answer(limit_answer(MessageType::WriteAck, 75), no_limit, boiler);
        CHECK(next_write(ours, no_limit, boiler) == Value());
    }
}

TEST_CASE("D4: at most three attempts, and not at all once there is a limit again") {
    const BoilerModel boiler;
    ChLimitWriter writer(Deviations{});
    (void)next_write(writer, 50, boiler);
    for (int i = 0; i < 100; ++i) {
        CHECK(next_write(writer, 0, boiler) == Value(80));  // nobody hears it
        writer.on_ignored(data_id::kDhwSetpoint);
    }
    for (int i = 0; i < 3; ++i) {
        CHECK(next_write(writer, 0, boiler) == Value(80));
        if (i == 0) {
            writer.on_answer(limit_answer(MessageType::DataInvalid, 80), 0, boiler);
        } else {
            writer.on_ignored(data_id::kMaxChSetpoint);
        }
    }
    CHECK(next_write(writer, 0, boiler) == Value());

    (void)next_write(writer, 50, boiler);
    CHECK(next_write(writer, 0, boiler) == Value(80));
    CHECK(next_write(writer, 55, boiler) == Value(55));
    writer.on_answer(limit_answer(MessageType::WriteAck, 55), 55, boiler);
    CHECK(next_write(writer, 0, boiler) == Value(80));
}

TEST_CASE("D4: the answer to a read is no answer to the write before") {
    const BoilerModel boiler;
    ChLimitWriter writer(Deviations{});
    (void)next_write(writer, 50, boiler);
    for (int i = 0; i < 4; ++i) {
        CHECK(next_write(writer, 0, boiler) == Value(80));  // nobody hears it
        CHECK(writer.next_value(0, boiler) == Value());
        writer.on_answer(limit_answer(MessageType::ReadAck, 50), 0, boiler);
    }
}

TEST_CASE("D4: a limit from 1 to 10 in the boiler is corrected once") {
    const BoilerModel boiler;
    ChLimitWriter ours(Deviations{});
    ChLimitWriter original(kOriginal);
    for (ChLimitWriter* const writer : {&ours, &original}) {
        writer->on_answer(limit_answer(MessageType::ReadAck, 11), 0, boiler);
        writer->on_answer(limit_answer(MessageType::ReadAck, 0), 0, boiler);  // no limit, but "nothing to say"
        writer->on_answer(limit_answer(MessageType::UnknownDataId, 10), 0, boiler);
        writer->on_answer({.type = MessageType::ReadAck, .data_id = data_id::kChBounds}, 0, boiler);
        CHECK(next_write(*writer, 0, boiler) == Value());
        writer->on_answer(limit_answer(MessageType::ReadAck, 10), 0, boiler);
    }
    CHECK(next_write(original, 0, boiler) == Value());
    CHECK(next_write(ours, 0, boiler) == Value(80));
    ours.on_answer(limit_answer(MessageType::WriteAck, 80), 0, boiler);
    ours.on_answer(limit_answer(MessageType::ReadAck, 10), 0, boiler);
    CHECK(next_write(ours, 0, boiler) == Value());
}

TEST_CASE("D4: a limit from 1 to 10 is corrected again after the user has had a limit") {
    const BoilerModel boiler;
    ChLimitWriter writer(Deviations{});
    for (int i = 0; i < 2; ++i) {
        writer.on_answer(limit_answer(MessageType::ReadAck, 10), 0, boiler);
        CHECK(next_write(writer, 0, boiler) == Value(80));
        writer.on_answer(limit_answer(MessageType::WriteAck, 80), 0, boiler);
        CHECK(next_write(writer, 50, boiler) == Value(50));
        CHECK(next_write(writer, 0, boiler) == Value(80));
        writer.on_answer(limit_answer(MessageType::WriteAck, 80), 0, boiler);
        CHECK(next_write(writer, 0, boiler) == Value());
    }
}

TEST_CASE("D4: a low limit in the boiler is left to the user's own limit") {
    const BoilerModel boiler;
    ChLimitWriter writer(Deviations{});
    writer.on_answer(limit_answer(MessageType::ReadAck, 10), 50, boiler);
    CHECK(next_write(writer, 50, boiler) == Value(50));
}

TEST_CASE("B79: a limit from before a restart is undone, once, and only if the boiler still says it") {
    const BoilerModel boiler;
    for (const bool is_refused : {false, true}) {
        ChLimitWriter writer(Deviations{});
        writer.restore(55);
        CHECK(next_write(writer, 0, boiler) == Value());  // the boiler has not said anything yet
        writer.on_answer(limit_answer(MessageType::DataInvalid, 55), 0, boiler);
        CHECK(next_write(writer, 0, boiler) == Value());
        CHECK(writer.limit_to_undo_c() == 55);
        writer.on_answer(limit_answer(MessageType::ReadAck, 55), 0, boiler);
        for (int i = 0; i < (is_refused ? 3 : 1); ++i) {
            CHECK(next_write(writer, 0, boiler) == Value(80));
            CHECK(writer.limit_to_undo_c() == 55);  // until the boiler has acknowledged
            writer.on_answer(limit_answer(is_refused ? MessageType::DataInvalid : MessageType::WriteAck, 80), 0,
                             boiler);
        }
        CHECK(writer.limit_to_undo_c() == (is_refused ? 55 : 0));  // refused: tried again after the next start
        writer.on_answer(limit_answer(MessageType::ReadAck, 55), 0, boiler);
        CHECK(next_write(writer, 0, boiler) == Value());
    }
}

TEST_CASE("B79: another limit in the boiler than the one from before a restart is its own") {
    const BoilerModel boiler;
    ChLimitWriter writer(Deviations{});
    writer.restore(55);
    writer.on_answer(limit_answer(MessageType::ReadAck, 60), 0, boiler);
    CHECK(writer.limit_to_undo_c() == 0);
    writer.on_answer(limit_answer(MessageType::ReadAck, 55), 0, boiler);
    CHECK(next_write(writer, 0, boiler) == Value());
}

TEST_CASE("B79: what is kept of a limit over a restart") {
    const BoilerModel boiler;
    ChLimitWriter ours(Deviations{});
    CHECK(ours.limit_to_undo_c() == 0);
    ours.restore(55);
    ours.on_answer(limit_answer(MessageType::ReadAck, 55), 50, boiler);  // the user has a limit
    CHECK(next_write(ours, 50, boiler) == Value(50));
    CHECK(ours.limit_to_undo_c() == 50);
    ours.on_answer(limit_answer(MessageType::WriteAck, 50), 50, boiler);
    CHECK(ours.limit_to_undo_c() == 50);
    ours.on_answer(limit_answer(MessageType::WriteAck, 50), 0, boiler);  // removed before the answer came
    CHECK(ours.limit_to_undo_c() == 50);
    CHECK(next_write(ours, 0, boiler) == Value(80));

    ChLimitWriter original(kOriginal);
    CHECK(next_write(original, 50, boiler) == Value(50));
    CHECK(original.limit_to_undo_c() == 0);
    original.restore(55);
    original.on_answer(limit_answer(MessageType::ReadAck, 55), 0, boiler);
    CHECK(original.limit_to_undo_c() == 0);
    CHECK(next_write(original, 0, boiler) == Value());
}

}  // namespace
}  // namespace ot3::link
