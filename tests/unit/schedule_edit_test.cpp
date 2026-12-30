#include "ot3/schedule_edit.h"

#include <doctest/doctest.h>

#include <array>
#include <optional>
#include <string>
#include <string_view>

#include "ot3/schedule_text.h"
#include "ot3/storage.h"

namespace {

using namespace ot3::schedule;

constexpr std::int64_t kSunday = 0;
constexpr std::int64_t kMonday = 1;
constexpr std::int64_t kTuesday = 2;
constexpr std::int32_t kHour = 60;

/// Nothing if the function returns nothing. `room`: characters.
template <typename Edit>
std::optional<std::string> edited(Edit edit, std::size_t room) {
    std::array<char, ot3::Storage::kLongestText> memory{};
    const std::optional<std::size_t> length = edit(std::span(memory).first(room));
    return length.has_value() ? std::optional(std::string(memory.data(), *length)) : std::nullopt;
}

std::optional<std::string> without(std::string_view schedule, std::int64_t weekday, std::size_t number,
                                   std::size_t room = ot3::Storage::kLongestText) {
    return edited([&](std::span<char> target) { return without_entry(schedule, weekday, number, target, {}); }, room);
}

NewEntry on(std::initializer_list<std::int64_t> weekdays, std::int32_t minute, float value_c) {
    NewEntry entry{.weekdays = {}, .minute = minute, .value_c = value_c};
    for (const std::int64_t weekday : weekdays) {
        entry.weekdays.at(static_cast<std::size_t>(weekday)) = true;
    }
    return entry;
}

std::optional<std::string> with(std::string_view schedule, const NewEntry& entry,
                                std::size_t room = ot3::Storage::kLongestText) {
    return edited([&](std::span<char> target) { return with_entry(schedule, entry, target, {}); }, room);
}

/// The text of Monday after an entry was added there.
std::string monday_with(const std::string& list, std::int32_t minute, float value_c) {
    const std::string rest = R"(,"tu":[],"we":[],"th":[],"fr":[],"sa":[],"su":[]})";
    const std::string text = with(R"({"mo":)" + list + "}", on({kMonday}, minute, value_c)).value_or("");
    REQUIRE(text.starts_with(R"({"mo":)"));
    REQUIRE(text.ends_with(rest));
    return text.substr(6, text.size() - 6 - rest.size());
}

}  // namespace

TEST_CASE("one entry goes, whichever of the day it is, and the rest is written anew") {
    const char* text = R"({"mo": [{"t": "06:00", "v": 21.50}, {"t": "08:00", "v": 18}, {"t": "22:30", "v": 16.5}],
                           "tu": [{"t": "07:15", "v": 20.3}]})";
    CHECK(without(text, kMonday, 0) ==
          R"({"mo":[{"t":"08:00","v":18},{"t":"22:30","v":16.5}],"tu":[{"t":"07:15","v":20.3}]})");
    CHECK(without(text, kMonday, 1) ==
          R"({"mo":[{"t":"06:00","v":21.5},{"t":"22:30","v":16.5}],"tu":[{"t":"07:15","v":20.3}]})");
    CHECK(without(text, kMonday, 2) ==
          R"({"mo":[{"t":"06:00","v":21.5},{"t":"08:00","v":18}],"tu":[{"t":"07:15","v":20.3}]})");
    CHECK(without(text, kTuesday, 0) ==
          R"({"mo":[{"t":"06:00","v":21.5},{"t":"08:00","v":18},{"t":"22:30","v":16.5}],"tu":[]})");
}

TEST_CASE("nothing is removed that is not there") {
    const char* text = R"({"mo":[{"t":"06:00","v":21}]})";
    CHECK_FALSE(without(text, kMonday, 1).has_value());
    CHECK_FALSE(without(text, kTuesday, 0).has_value());
    CHECK_FALSE(without("", kMonday, 0).has_value());
    CHECK_FALSE(without("[1]", kMonday, 0).has_value());
    CHECK_FALSE(without(R"({"mo":[{"t":"06:00","v":21}])", kMonday, 0).has_value());
}

TEST_CASE("every object of the list counts and can go, also one that never acts; what else stands there stays") {
    const char* text = R"({"mo":[5,{"t":"25:00","v":1},"{t:'1:00',v:1}",{"t":"06:00","v":21},{"t":"07:00"}]})";
    CHECK(without(text, kMonday, 0) == R"({"mo":[5,"{t:'1:00',v:1}",{"t":"06:00","v":21},{"t":"07:00"}]})");
    CHECK(without(text, kMonday, 1) == R"({"mo":[5,{"t":"25:00","v":1},"{t:'1:00',v:1}",{"t":"07:00"}]})");
    CHECK(without(text, kMonday, 2) == R"({"mo":[5,{"t":"25:00","v":1},"{t:'1:00',v:1}",{"t":"06:00","v":21}]})");
    CHECK_FALSE(without(text, kMonday, 3).has_value());
}

TEST_CASE("of two days with the same name the last one counts") {
    CHECK(without(R"({"mo":[{"t":"01:00","v":1}],"x":7,"mo":[{"t":"02:00","v":2},{"t":"03:00","v":3}]})", kMonday, 0) ==
          R"({"mo":[{"t":"03:00","v":3}],"x":7})");
}

TEST_CASE("the first point of a schedule brings all days, as in the original") {
    // Vector 05d-pages.json, form_added.
    const char* expected =
        R"({"mo":[{"t":"00:00","v":16}],"tu":[],"we":[],"th":[{"t":"00:00","v":16}],"fr":[],"sa":[],"su":[]})";
    CHECK(with("{}", on({1, 4}, 0, 16.0F)) == expected);
    CHECK(with("", on({1, 4}, 0, 16.0F)) == expected);
    CHECK_FALSE(with("[1]", on({1, 4}, 0, 16.0F)).has_value());
}

TEST_CASE("a day that is missing or no list gets one, the others stay as they are") {
    CHECK(with(R"({"su":[{"t":"9:00","v":5}],"mo":null})", on({kMonday, kSunday}, 10 * kHour, 20.3F)) ==
          R"({"su":[{"t":"9:00","v":5},{"t":"10:00","v":20.3}],"mo":null,"mo":[{"t":"10:00","v":20.3}],)"
          R"("tu":[],"we":[],"th":[],"fr":[],"sa":[]})");
}

TEST_CASE("a new entry goes before what has no usable time") {
    CHECK(monday_with(R"(["{t:'1:00',v:1}"])", 6 * kHour, 20.0F) == R"([{"t":"06:00","v":20},"{t:'1:00',v:1}"])");
    CHECK(monday_with(R"([{"t":"05:00"},{"t":"25:00","v":1}])", 6 * kHour, 20.0F) ==
          R"([{"t":"05:00"},{"t":"06:00","v":20},{"t":"25:00","v":1}])");
}

TEST_CASE("a new entry stands in the order of time, behind those of the same time") {
    const std::string two = R"([{"t":"06:00","v":21},{"t":"22:00","v":16}])";
    CHECK(monday_with(two, 5 * kHour, 5.0F) == R"([{"t":"05:00","v":5},{"t":"06:00","v":21},{"t":"22:00","v":16}])");
    CHECK(monday_with(two, 6 * kHour, 21.0F) == R"([{"t":"06:00","v":21},{"t":"06:00","v":21},{"t":"22:00","v":16}])");
    CHECK(monday_with(two, 6 * kHour, 18.0F) == R"([{"t":"06:00","v":21},{"t":"06:00","v":18},{"t":"22:00","v":16}])");
    CHECK(monday_with(two, (6 * kHour) + 1, 30.0F) ==
          R"([{"t":"06:00","v":21},{"t":"06:01","v":30},{"t":"22:00","v":16}])");
    CHECK(monday_with(two, (24 * kHour) - 1, 9.9F) ==
          R"([{"t":"06:00","v":21},{"t":"22:00","v":16},{"t":"23:59","v":9.9}])");
    // Not in order before: still behind the one with the same time.
    CHECK(monday_with(R"([{"t":"22:00","v":1},{"t":"12:00","v":2},{"t":"06:00","v":3}])", 12 * kHour, 4.0F) ==
          R"([{"t":"22:00","v":1},{"t":"12:00","v":2},{"t":"06:00","v":3},{"t":"12:00","v":4}])");
    CHECK(monday_with("[7]", 0, 8.0F) == R"([{"t":"00:00","v":8},7])");
}

TEST_CASE("what does not fit is not written, down to the last character") {
    const NewEntry entry = on({1, 2, 3, 4, 5, 6, 0}, 6 * kHour, 21.5F);
    const std::string full = with("{}", entry).value_or("");
    REQUIRE(full.size() == (7 * (8 + 22)) + 1);  // per day "mo":[], and an entry; braces instead of the last comma
    CHECK(with("{}", entry, full.size()) == full);
    for (std::size_t room = 0; room < full.size(); ++room) {
        CAPTURE(room);
        CHECK_FALSE(with("{}", entry, room).has_value());
    }
    CHECK(without(full, kSunday, 0, full.size()).has_value());
    CHECK_FALSE(without(full, kSunday, 0, full.size() - 1).has_value());
}

TEST_CASE("the time of an entry has two digits for hours and minutes") {
    const auto text = [](std::int32_t minute) {
        const ClockText time = clock_text(minute);
        return std::string(time.data(), time.size());
    };
    CHECK(text(0) == "00:00");
    CHECK(text(69) == "01:09");
    CHECK(text((23 * kHour) + 50) == "23:50");
}
