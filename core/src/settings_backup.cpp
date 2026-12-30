#include "ot3/settings_backup.h"

#include <array>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <system_error>

#include "ot3/json_number.h"
#include "ot3/json_text.h"

namespace ot3::settings {

namespace {

// Functions marked noinline keep their stack frames apart, so that they do not add up in one.

[[gnu::noinline]] bool put_text(std::string_view text, TextSink& sink) {
    bool taken = sink.put("\"");
    while (taken && !text.empty()) {
        std::size_t plain = 0;
        while (plain < text.size() && escape_of(text[plain]).empty()) {
            ++plain;
        }
        if (plain > 0) {
            taken = sink.put(text.substr(0, plain));
            text.remove_prefix(plain);
        } else {
            taken = sink.put(escape_of(text.front()));
            text.remove_prefix(1);
        }
    }
    return taken && sink.put("\"");
}

[[gnu::noinline]] bool put_whole(std::int32_t value, TextSink& sink) {
    constexpr std::size_t kLongest = 11;  // -2147483648
    std::array<char, kLongest> digits{};
    const auto [end, error] = std::to_chars(digits.begin(), digits.end(), value);
    return error == std::errc{} && sink.put(std::string_view(digits.data(), end));
}

[[gnu::noinline]] bool put_number(float value, TextSink& sink) {
    control::NumberBuffer digits{};
    return sink.put(write_exact_json_number(value, digits));
}

[[gnu::noinline]] bool put_value(const Value& value, TextSink& sink) {
    if (const std::string_view* text = std::get_if<std::string_view>(&value)) {
        return put_text(*text, sink);
    }
    if (const float* number = std::get_if<float>(&value)) {
        return put_number(*number, sink);
    }
    if (const std::int32_t* whole = std::get_if<std::int32_t>(&value)) {
        return put_whole(*whole, sink);
    }
    if (const std::uint8_t* byte = std::get_if<std::uint8_t>(&value)) {
        return put_whole(*byte, sink);
    }
    return sink.put(*std::get_if<bool>(&value) ? "true" : "false");
}

}  // namespace

bool write_answer(const RestoreOutcome& outcome, TextSink& sink) {
    if (!sink.put(text_of(outcome.refusal))) {
        return false;
    }
    std::string_view before = ". Skipped, because the value cannot be used: ";
    for (const Row& row : kTable) {
        if (outcome.skipped[index_of(row.id)]) {
            if (!sink.put(before) || !sink.put(row.key)) {
                return false;
            }
            before = ", ";
        }
    }
    return !outcome.page_is_open || sink.put(". This page is not protected until a password is set");
}

bool write_backup(const Settings& settings, TextSink& sink) {
    std::string_view before = "{\r\n  \"";
    for (const Row& row : kTable) {
        if (is_ours(row.id) && settings.is_unset(row.id)) {
            continue;  // restored, it would look like a choice of the user
        }
        if (!sink.put(before) || !sink.put(row.key) || !sink.put("\": ") || !put_value(settings.value(row.id), sink)) {
            return false;
        }
        before = ",\r\n  \"";
    }
    return sink.put("\r\n}");
}

}  // namespace ot3::settings
