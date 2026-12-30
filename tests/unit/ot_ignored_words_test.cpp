// Which words count as ignored by the boiler, and which as lost on the way.
#include "ot3/ot_ignored_words.h"

#include <doctest/doctest.h>

#include "../ot_boiler_word.h"
#include "original_behaviour.h"
#include "ot3/ot_data_id.h"
#include "ot3/ot_frame.h"
#include "ot3/ot_link.h"

namespace ot3::link {
namespace {

using Id = std::optional<std::uint8_t>;

/// Words 1, 2 and 3 in a row. Word 1 is answered, word 2 fails.
struct ThreeWords {
    explicit ThreeWords(bool first_is_answered = true) {
        words.on_new_word(1);
        if (first_is_answered) {
            CHECK(words.on_answer(1) == Id());
        }
        words.on_new_word(2);
        words.on_failure();
    }

    IgnoredWords words;
};

TEST_CASE("a word is ignored if it fails between two answered ones") {
    ThreeWords test;
    test.words.on_failure();
    test.words.on_new_word(3);
    CHECK(test.words.on_answer(2) == Id());  // of nobody knows which word
    CHECK(test.words.on_answer(3) == Id(2));
    CHECK(test.words.on_answer(3) == Id());  // reported once
    test.words.on_new_word(4);
    CHECK(test.words.on_answer(4) == Id());
}

TEST_CASE("a word that is answered after all is not ignored") {
    ThreeWords test;
    CHECK(test.words.on_answer(2) == Id());
    test.words.on_new_word(3);
    CHECK(test.words.on_answer(3) == Id());
}

TEST_CASE("a link that fails before the word, or is still down after it, tells nothing") {
    ThreeWords down_before(false);
    down_before.words.on_new_word(3);
    CHECK(down_before.words.on_answer(3) == Id());

    ThreeWords back_during_the_next_word;
    back_during_the_next_word.words.on_new_word(3);
    back_during_the_next_word.words.on_failure();
    CHECK(back_during_the_next_word.words.on_answer(3) == Id());

    ThreeWords down_after;
    down_after.words.on_new_word(3);
    down_after.words.on_new_word(4);
    CHECK(down_after.words.on_answer(4) == Id());
}

TEST_CASE("a word without a report of the STM32 is not ignored, however often") {
    IgnoredWords words;
    for (int i = 0; i < 10; ++i) {
        words.on_new_word(1);
        CHECK(words.on_answer(1) == Id());
        words.on_new_word(2);
    }
}

/// How often an ID is written within three hours, without the repetitions, if the STM32 reports `status` for this ID
/// and success for all others. Hot water is off; the user's flow limit is removed after its first write.
int count_writes(std::uint8_t id, std::uint8_t status) {
    OpenThermLink link = make_link(0);
    link.settings.max_ch_setpoint_c = 50;
    int count = 0;
    std::uint8_t last_id = 0;
    for (std::uint32_t now_ms = 0; now_ms < 3 * 3'600'000; now_ms += 500) {
        const PassResult pass = exchange(link, now_ms, {});
        if (!pass.sent.has_value()) {
            continue;
        }
        const Frame word = parse_word(pass.sent->word);
        count += word.data_id == id && last_id != id && word.type == MessageType::WriteData ? 1 : 0;
        link.settings.max_ch_setpoint_c = count > 0 ? 0 : 50;
        last_id = word.data_id;
        const std::uint32_t good = test::boiler_word(MessageType::WriteAck, last_id, 0x0303);
        (void)handle_answer(link, now_ms + 100,
                            last_id == id ? OpenThermAnswer{.word = 0, .status = status}
                                          : OpenThermAnswer{.word = good, .status = answer_status::kSuccess});
    }
    return count;
}

TEST_CASE("the link gives up a setpoint that is ignored, and not one that the STM32 has not sent") {
    CHECK(count_writes(data_id::kDhwSetpoint, answer_status::kTimeout) == 3);
    CHECK(count_writes(data_id::kDhwSetpoint, answer_status::kNotInitialised) > 20);
    CHECK(count_writes(data_id::kMaxChSetpoint, answer_status::kTimeout) == 1 + 3);
    CHECK(count_writes(data_id::kMaxChSetpoint, answer_status::kNotInitialised) > 20);
}

TEST_CASE("B145: a word with the modulation limit counts once it is answered, the original counts it at once") {
    for (const MessageType type : {MessageType::WriteAck, MessageType::UnknownDataId, MessageType::DataInvalid}) {
        const OpenThermAnswer answer = {.word = test::boiler_word(type, data_id::kMaxModulation, 0),
                                        .status = answer_status::kSuccess};
        const OpenThermAnswer other_answer = {.word = test::boiler_word(MessageType::ReadAck, data_id::kPressure, 0),
                                              .status = answer_status::kSuccess};
        OpenThermLink link = make_link(0, test::only(&Deviations::modulation_limit_counts_if_heard));
        OpenThermLink original = make_link(0, test::as_the_original());
        for (OpenThermLink* const each : {&link, &original}) {
            (void)build_word_for(*each, data_id::kMaxModulation, 0, {});
        }
        CHECK(link.history.max_modulation_sent == 0);
        CHECK(original.history.max_modulation_sent == 1);
        for (OpenThermLink* const each : {&link, &original}) {
            (void)handle_answer(*each, 100, other_answer);
            (void)handle_answer(*each, 100, {.word = answer.word, .status = answer_status::kTimeout});
            (void)handle_answer(*each, 200, answer);
            CHECK(each->history.max_modulation_sent == 1);
        }
    }
}

TEST_CASE("B145: the answer to a word with the old limit does not count for the new one") {
    OpenThermLink link = make_link(0);
    (void)build_word_for(link, data_id::kMaxModulation, 0, {});
    set_max_modulation(link, 40, false);
    (void)handle_answer(link, 100,
                        {.word = test::boiler_word(MessageType::WriteAck, data_id::kMaxModulation, 0),
                         .status = answer_status::kSuccess});
    CHECK(link.history.max_modulation_sent == 0);
}

}  // namespace
}  // namespace ot3::link
