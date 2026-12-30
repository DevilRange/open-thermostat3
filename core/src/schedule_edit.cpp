#include "ot3/schedule_edit.h"

#include "ot3/calendar.h"
#include "ot3/json_number.h"
#include "ot3/json_reader.h"
#include "ot3/json_writer.h"

namespace ot3::schedule {

namespace {

constexpr JsonReading kStored = JsonReading::AsTheOriginal;

/// A text in memory of a fixed size, into which pieces are put and from which pieces are taken.
class EditedText {
public:
    EditedText(std::span<char> memory, std::size_t length) : memory_(memory), length_(length) {}

    [[nodiscard]] std::string_view view() const { return {memory_.data(), length_}; }
    [[nodiscard]] std::size_t size() const { return length_; }
    /// `part`: a piece of view().
    [[nodiscard]] std::size_t begin_of(std::string_view part) const {
        return static_cast<std::size_t>(part.data() - memory_.data());
    }

    // Loops instead of the algorithms of the library, which need too much stack in the test builds.

    /// False if there is not enough room.
    [[nodiscard]] bool insert(std::size_t place, std::string_view piece) {
        if (piece.size() > memory_.size() - length_) {
            return false;
        }
        for (std::size_t end = length_; end > place; --end) {
            memory_[end - 1 + piece.size()] = memory_[end - 1];
        }
        length_ += piece.size();
        for (const char character : piece) {
            memory_[place] = character;
            ++place;
        }
        return true;
    }
    [[nodiscard]] bool insert_before_end(std::string_view piece) { return insert(length_ - 1, piece); }

    void erase(std::size_t place, std::size_t count) {
        length_ -= count;
        for (; place < length_; ++place) {
            memory_[place] = memory_[place + count];
        }
    }

private:
    std::span<char> memory_;
    std::size_t length_;
};

// Functions marked noinline keep their stack frames apart, so that they do not add up in one.

/// The text written anew: every name once, no blanks. Nothing if it is no object or does not fit.
[[gnu::noinline]] std::optional<EditedText> rewrite(std::string_view schedule, std::span<char> target) {
    JsonCursor cursor(schedule, kStored);
    const JsonValue value = cursor.value();
    if (cursor.broken() || value.type != JsonValue::Type::Object) {
        return std::nullopt;
    }
    const std::optional<std::size_t> length = write_compact(value, target, kStored);
    return length.has_value() ? std::optional(EditedText(target, *length)) : std::nullopt;
}

[[gnu::noinline]] JsonValue member_of(std::string_view schedule, std::int64_t weekday) {
    return find_member({schedule, kStored}, day_name(weekday));
}

/// The place behind the last entry that is not later than `minute`; 0 if all are later or have no time.
[[gnu::noinline]] std::size_t place_after(const EditedText& text, std::int64_t weekday, std::int32_t minute,
                                          const ScheduleDeviations& fixes) {
    std::size_t place = 0;
    DayEntries entries(text.view(), weekday, fixes);
    while (const std::optional<Entry> other = entries.next()) {
        if (other->minute <= minute) {
            place = text.begin_of(other->written) + other->written.size();
        }
    }
    return place;
}

/// A day that is missing, or no list, gets an empty one. Of two members with one name the last one counts.
[[gnu::noinline]] bool add_day(EditedText& text, std::int64_t weekday) {
    if (member_of(text.view(), weekday).type == JsonValue::Type::Array) {
        return true;
    }
    return (text.view() == "{}" || text.insert_before_end(",")) && text.insert_before_end("\"") &&
           text.insert_before_end(day_name(weekday)) && text.insert_before_end("\":[]");
}

[[gnu::noinline]] bool insert_entry(EditedText& text, std::size_t place, const NewEntry& entry) {
    control::NumberBuffer digits{};
    const std::string_view value = write_json_number(entry.value_c, digits);
    const ClockText time = clock_text(entry.minute);
    // From the end to the beginning, so that the place stays the same.
    return text.insert(place, "}") && text.insert(place, value) && text.insert(place, R"(","v":)") &&
           text.insert(place, {time.data(), time.size()}) && text.insert(place, R"({"t":")");
}

[[gnu::noinline]] bool insert_on(EditedText& text, std::int64_t weekday, const NewEntry& entry,
                                 const ScheduleDeviations& fixes) {
    if (const std::size_t place = place_after(text, weekday, entry.minute, fixes); place > 0) {
        return insert_entry(text, place, entry) && text.insert(place, ",");
    }
    const std::string_view list = member_of(text.view(), weekday).raw;
    const std::size_t place = text.begin_of(list) + 1;
    return (list == "[]" || text.insert(place, ",")) && insert_entry(text, place, entry);
}

/// As it stands in the text; empty if there is no such entry.
[[gnu::noinline]] std::string_view entry_with(std::size_t number, std::string_view schedule, std::int64_t weekday,
                                              const ScheduleDeviations& fixes) {
    DayEntries entries(schedule, weekday, fixes);
    while (const std::optional<Entry> entry = entries.next()) {
        if (number == 0) {
            return entry->written;
        }
        --number;
    }
    return {};
}

/// With the comma before it or, if it is the first one, with that behind it.
[[gnu::noinline]] void erase_entry(EditedText& text, std::string_view entry) {
    const std::size_t begin = text.begin_of(entry);
    if (text.view()[begin - 1] == ',') {
        text.erase(begin - 1, entry.size() + 1);
    } else {
        text.erase(begin, entry.size() + (text.view()[begin + entry.size()] == ',' ? 1 : 0));
    }
}

}  // namespace

std::optional<std::size_t> without_entry(std::string_view schedule, std::int64_t weekday, std::size_t number,
                                         std::span<char> target, const ScheduleDeviations& fixes) {
    std::optional<EditedText> text = rewrite(schedule, target);
    if (!text.has_value()) {
        return std::nullopt;
    }
    const std::string_view entry = entry_with(number, text->view(), weekday, fixes);
    if (entry.empty()) {
        return std::nullopt;
    }
    erase_entry(*text, entry);
    return text->size();
}

std::optional<std::size_t> with_entry(std::string_view schedule, const NewEntry& entry, std::span<char> target,
                                      const ScheduleDeviations& fixes) {
    std::optional<EditedText> text = rewrite(schedule.empty() ? "{}" : schedule, target);
    if (!text.has_value()) {
        return std::nullopt;
    }
    for (std::int64_t day = 1; day <= kDaysPerWeek; ++day) {  // Monday first, as in the original
        const std::int64_t weekday = day % kDaysPerWeek;
        if (!add_day(*text, weekday) || (std::span(entry.weekdays)[static_cast<std::size_t>(weekday)] &&
                                         !insert_on(*text, weekday, entry, fixes))) {
            return std::nullopt;
        }
    }
    return text->size();
}

}  // namespace ot3::schedule
