// The answers of the requests for the update (F08, section 9).
#include <doctest/doctest.h>

#include <string>

#include "nothing_known.h"
#include "ot3/update/state_text.h"
#include "update_doubles.h"

namespace {

using namespace ot3::update;
using ot3::test::program;

struct Answers {
    std::array<char, kStateTextBytes> memory{};

    std::string of(const UpdateState& state, bool has_password = false) {
        return std::string(state_text(memory, state, has_password));
    }
};

std::string repeated(std::string_view digits) {
    std::string text;
    for (std::size_t i = 0; i < kDigestBytes; ++i) {
        text += digits;
    }
    return text;
}

UpdateRecord record(Outcome outcome, ReturnReason reason) {
    UpdateRecord last;
    (void)last.from.append("1.2.0");
    (void)last.to.append("1.3.0");
    last.build.fill(0xA5);
    last.outcome = outcome;
    last.reason = reason;
    return last;
}

TEST_CASE("state: before the first update") {
    Answers answers;
    UpdateState state = ot3::test::kNoUpdate;
    state.is_previous_known = true;
    state.installed = program("1.2.0", 0x0F);
    (void)state.installed.built.append("2026-12-29 18:20");
    state.slot_bytes = 3997696;
    state.returns_by_itself = true;
    CHECK(answers.of(state) == R"({"installed":{"version":"1.2.0","built":"2026-12-29 18:20","build":")" +
                                   repeated("0f") + R"(","vendor":false},"previous":null,"slot":3997696,"trial":0,)" +
                                   R"("passed":true,"last":null,"rollback":true,"password":false})");
}

TEST_CASE("state: nobody has looked into the other slot since the start") {
    Answers answers;
    UpdateState state = ot3::test::kNoUpdate;
    CHECK(answers.of(state).find(R"("previous":null,"looking":true,"slot":)") != std::string::npos);
    state.is_previous_known = true;
    CHECK(answers.of(state).find("looking") == std::string::npos);
}

TEST_CASE("state: a trial, and what became of it") {
    Answers answers;
    UpdateState state = ot3::test::kNoUpdate;
    state.is_previous_known = true;
    state.installed = program("1.3.0", 3);
    state.previous = program("3.0.0", 2);
    state.previous->is_vendors = true;
    state.trial_seconds_left = 540;
    state.returns_by_itself = false;
    state.last = record(Outcome::Pending, ReturnReason::None);
    std::string text = answers.of(state, true);
    CHECK(text.find(R"("previous":{"version":"3.0.0")") != std::string::npos);
    CHECK(text.find(R"("vendor":true},"slot":0,"trial":540,"passed":false,"last":null,"rollback":false,)"
                    R"("password":true})") != std::string::npos);

    state.last = record(Outcome::Confirmed, ReturnReason::None);
    text = answers.of(state);
    CHECK(text.find(R"("last":{"from":"1.2.0","to":"1.3.0","build":")" + repeated("a5") +
                    R"(","result":"confirmed","reason":"","seen":false})") != std::string::npos);

    state.last->lost = {.boiler = true, .room = true};
    CHECK(answers.of(state).find(R"("seen":false,"lost":["boiler","room"]})") != std::string::npos);
    state.last->lost = {.boiler = false, .room = true};
    CHECK(answers.of(state).find(R"("seen":false,"lost":["room"]})") != std::string::npos);
    state.last->outcome = Outcome::Kept;
    CHECK(answers.of(state).find("lost") == std::string::npos);

    constexpr std::array<std::string_view, 7> kNames = {"crash",    "stm32",    "wifi", "web",
                                                        "settings", "restarts", "user"};
    for (std::size_t i = 0; i < kNames.size(); ++i) {
        state.last = record(Outcome::Returned, static_cast<ReturnReason>(i + 1));
        state.last->is_seen = true;
        const std::string end = R"("result":"returned","reason":")" + std::string(kNames.at(i)) + R"(","seen":true})";
        CHECK(answers.of(state).find(end) != std::string::npos);
    }

    state.last = record(Outcome::Kept, ReturnReason::Wifi);
    CHECK(answers.of(state).find(R"("result":"kept","reason":"wifi","seen":false})") != std::string::npos);
}

TEST_CASE("state: the longest answer has room, also if every character needs an escape") {
    Answers answers;
    UpdateState state = ot3::test::kNoUpdate;
    state.is_previous_known = true;
    FileFacts longest;
    (void)longest.version.append(std::string(FileFacts::kTextBytes, '"'));
    (void)longest.built.append(std::string(FileFacts::kBuiltBytes, '\\'));
    state.installed = longest;
    state.previous = longest;
    state.slot_bytes = 0xFFFFFFFF;
    state.trial_seconds_left = 0xFFFFFFFF;
    state.last = record(Outcome::Confirmed, ReturnReason::Restarts);
    state.last->from = longest.version;
    state.last->to = longest.version;
    CHECK(answers.of(state).ends_with(R"("password":false})"));
}

TEST_CASE("state: a file is taken or refused") {
    std::array<char, kStateTextBytes> memory{};
    CHECK(accepted_text(memory, "1.3.0") == R"({"ok":true,"id":"1.3.0"})");
    CHECK(refusal_text(memory, "project", R"(This file is for another device (a"b).)") ==
          R"({"error":"project","text":"This file is for another device (a\"b)."})");
}

}  // namespace
