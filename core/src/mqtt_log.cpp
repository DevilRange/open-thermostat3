#include "ot3/mqtt_log.h"

#include "ot3/mqtt_text.h"

namespace ot3::mqtt {

namespace {

// Functions marked noinline keep their stack frames apart, so that the frames of a message do not add up in one.

/// Writes the word as the console line without its line feed.
template <typename Write>
[[gnu::noinline]] void write_word(const link::TrafficEntry& entry, bool all_digits, const Write& write) {
    const link::TrafficLine line(entry, all_digits);
    std::string_view text = line.text();
    text.remove_suffix(1);
    write(text);
}

[[gnu::noinline]] void write_line(TextWriter& out, const link::TrafficEntry& entry, bool with_time, bool all_digits) {
    if (with_time) {
        out.put_whole(entry.time_ms);
        out.put(' ');
    }
    write_word(entry, all_digits, [&out](std::string_view word) { out.put(word); });
}

[[gnu::noinline]] void write_item(JsonWriter& json, const link::TrafficEntry& entry, bool with_time, bool all_digits) {
    if (with_time) {
        json.open('{');
        json.name("timestamp").whole(entry.time_ms);
        json.name("command");
    }
    write_word(entry, all_digits, [&json](std::string_view word) { json.text(word); });
    if (with_time) {
        json.close('}');
    }
}

[[gnu::noinline]] std::optional<std::string_view> write_lines(std::span<const link::TrafficEntry> entries,
                                                              bool with_time, bool all_digits, std::span<char> buffer) {
    TextWriter out(buffer);
    bool is_first = true;
    for (const link::TrafficEntry& entry : entries) {
        if (!is_first) {
            out.put('\n');
        }
        write_line(out, entry, with_time, all_digits);
        is_first = false;
    }
    return out.text();
}

[[gnu::noinline]] std::optional<std::string_view> write_list(std::span<const link::TrafficEntry> entries,
                                                             bool with_time, bool all_digits, std::span<char> buffer) {
    JsonWriter json(buffer);
    json.open('[');
    for (const link::TrafficEntry& entry : entries) {
        write_item(json, entry, with_time, all_digits);
    }
    json.close(']');
    return json.result();
}

}  // namespace

LogFormat log_format(std::uint8_t setting) {
    return setting <= static_cast<std::uint8_t>(LogFormat::ListWithTime) ? static_cast<LogFormat>(setting)
                                                                         : LogFormat::None;
}

std::optional<std::string_view> write_log(LogFormat format, std::span<const link::TrafficEntry> entries,
                                          bool all_digits, std::span<char> buffer) {
    if (format == LogFormat::None || entries.empty()) {
        return std::string_view();
    }
    const bool with_time = format == LogFormat::LinesWithTime || format == LogFormat::ListWithTime;
    if (format == LogFormat::Lines || format == LogFormat::LinesWithTime) {
        return write_lines(entries, with_time, all_digits, buffer);
    }
    return write_list(entries, with_time, all_digits, buffer);
}

}  // namespace ot3::mqtt
