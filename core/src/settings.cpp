#include "ot3/settings.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <optional>

namespace ot3::settings {

namespace {

constexpr float kSameFloat = 0.000001F;  // spec 03a, 3

constexpr bool table_is_in_order() {
    std::size_t texts = 0;
    for (std::size_t i = 0; i < kCount; ++i) {
        if (index_of(std::span(kTable)[i].id) != i) {
            return false;
        }
        if (type_of(std::span(kTable)[i].id) == Type::Text) {
            ++texts;
        }
    }
    return texts == TextPool::kTexts;
}
static_assert(table_is_in_order(),
              "each setting stands at the place of its Id, and the pool has a place for each text");

/// The place of a text setting in the pool: the number of text settings before it.
std::size_t text_index(Id id) {
    const auto rows_before = std::span(kTable).first(index_of(id));
    return static_cast<std::size_t>(
        std::ranges::count_if(rows_before, [](const Row& row) { return type_of(row.id) == Type::Text; }));
}

/// The bits that stand for a value which is not a text.
std::uint32_t bits_of(const Value& value) {
    if (const float* number = std::get_if<float>(&value)) {
        return std::bit_cast<std::uint32_t>(*number);
    }
    if (const std::int32_t* whole = std::get_if<std::int32_t>(&value)) {
        return std::bit_cast<std::uint32_t>(*whole);
    }
    if (const std::uint8_t* byte = std::get_if<std::uint8_t>(&value)) {
        return *byte;
    }
    return std::get_if<bool>(&value) != nullptr && *std::get_if<bool>(&value) ? 1 : 0;
}

bool same(const Value& left, const Value& right) {
    const float* old_number = std::get_if<float>(&left);
    const float* new_number = std::get_if<float>(&right);
    if (old_number != nullptr && new_number != nullptr) {
        return std::fabs(*old_number - *new_number) < kSameFloat;
    }
    return left == right;
}

}  // namespace

std::optional<Id> find_key(std::string_view key) {
    const auto* const row = std::ranges::find(kTable, key, &Row::key);
    return row == kTable.end() ? std::nullopt : std::optional(row->id);
}

Settings::Settings() {
    for (const Row& row : kTable) {
        static_cast<void>(load(row.id, row.standard));  // cannot fail: the defaults have the right types and are short
    }
}

Value Settings::value(Id id) const {
    const std::uint32_t bits = std::span(bits_)[index_of(id)];
    switch (type_of(id)) {
        case Type::Flag:
            return bits != 0;
        case Type::Byte:
            return static_cast<std::uint8_t>(bits);
        case Type::Whole:
            return std::bit_cast<std::int32_t>(bits);
        case Type::Number:
            return std::bit_cast<float>(bits);
        case Type::Text:
            break;
    }
    return texts_.get(text_index(id));
}

bool Settings::set(Id id, const Value& new_value) {
    if (!is_unset(id) && same(value(id), new_value)) {
        return true;
    }
    if (!load(id, new_value)) {
        return false;
    }
    mark_changed(id);
    return true;
}

bool Settings::load(Id id, const Value& stored) {
    if (stored.index() != row_of(id).standard.index()) {
        return false;
    }
    if (const std::string_view* text = std::get_if<std::string_view>(&stored)) {
        if (!buffer_text(*text)) {
            return false;
        }
        load_text(id, text->size());
        return true;
    }
    std::uint32_t& bits = std::span(bits_)[index_of(id)];
    bits = bits_of(stored);
    return true;
}

void Settings::load_text(Id id, std::size_t length) {
    texts_.take_spare(text_index(id), length);
}

void Settings::take_text(Id id, std::size_t length) {
    const std::string_view new_text(text_buffer().data(), length);
    if (is_unset(id) || new_text != texts_.get(text_index(id))) {
        load_text(id, length);
        mark_changed(id);
    }
}

bool Settings::buffer_text(std::string_view text) {
    const std::span<char> buffer = text_buffer();
    if (text.size() > buffer.size()) {
        return false;
    }
    std::ranges::copy(text, buffer.begin());
    return true;
}

void Settings::announce(Id id) {
    ++revision_;
    std::uint32_t& changed_at = std::span(changed_at_)[index_of(id)];
    changed_at = revision_;
}

void Settings::mark_changed(Id id) {
    announce(id);
    unsaved_[index_of(id)] = true;
    unset_[index_of(id)] = false;
}

std::bitset<kCount> ours_in_use(const Settings& settings) {
    std::bitset<kCount> in_use;
    for (const Row& row : kTable) {
        in_use[index_of(row.id)] = is_ours(row.id) && !same(settings.value(row.id), row.standard);
    }
    if (same(settings.value(Id::PidFloor), kStartFloorC)) {
        in_use.reset(index_of(Id::PidFloor));
    }
    return in_use;
}

void reset_ours(Settings& settings) {
    const std::bitset<kCount> in_use = ours_in_use(settings);
    for (const Row& row : kTable) {
        if (in_use[index_of(row.id)]) {
            static_cast<void>(settings.set(row.id, row.standard));  // cannot fail, as in the constructor
        }
    }
}

void announce_learned_value(Settings& settings, Id id) {
    if (is_learned(id)) {
        settings.announce(id);
    }
}

void reset_to_defaults(Settings& settings) {
    for (const Row& row : kTable) {
        static_cast<void>(settings.set(row.id, row.standard));  // cannot fail, as in the constructor
        announce_learned_value(settings, row.id);
    }
}

void set_start_values(Settings& settings) {
    settings.set<Id::PidKp>(kStartKp);
    settings.set<Id::PidKi>(kStartKi);
    settings.set<Id::PidFloor>(kStartFloorC);
}

void reset_as_new(Settings& settings, bool ours_are_stored) {
    reset_to_defaults(settings);
    if (ours_are_stored) {
        set_start_values(settings);
    }
}

}  // namespace ot3::settings
