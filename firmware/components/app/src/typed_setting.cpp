#include "typed_setting.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <variant>

#include "ot3/json_text.h"
#include "ot3/settings_requests.h"

namespace ot3::app {
namespace {

using settings::Id;
using settings::Type;

/// `{"key":value}` for one setting, as in a backup.
class OneSetting {
public:
    /// Empty if the word is no value for the setting.
    [[nodiscard]] std::string_view write(const settings::Row& row, std::string_view word) {
        add("{\"");
        add(row.key);
        add("\":");
        if (!add_value(static_cast<Type>(row.standard.index()), word)) {
            return {};
        }
        add("}");
        return is_full_ ? std::string_view() : std::string_view(text_.data(), size_);
    }

private:
    [[nodiscard]] bool add_value(Type type, std::string_view word) {
        if (type == Type::Flag) {
            const std::optional<bool> on = switch_position(word);
            add(on.value_or(false) ? "true" : "false");
            return on.has_value();
        }
        if (type != Type::Text) {
            add(word);
            return control::parse_number(word).has_value();
        }
        add("\"");
        for (const char& character : word) {
            const std::string_view escape = escape_of(character);
            add(escape.empty() ? std::string_view(&character, 1) : escape);
        }
        add("\"");
        return true;
    }

    void add(std::string_view part) {
        if (part.size() > text_.size() - size_) {
            is_full_ = true;
            return;
        }
        std::ranges::copy(part, std::span(text_).subspan(size_).begin());
        size_ += part.size();
    }

    static constexpr std::size_t kRoom = 320;
    std::array<char, kRoom> text_{};
    std::size_t size_ = 0;
    bool is_full_ = false;
};

bool is_secret(Id id) {
    constexpr std::array kSecrets{
        Id::MqttPass, Id::WeatherApi, Id::OpenWeatherApi, Id::RemoteJwt, Id::RemotePass, Id::WebAuthHash,
    };
    return std::ranges::find(kSecrets, id) != kSecrets.end();
}

}  // namespace

std::optional<bool> switch_position(std::string_view word) {
    if (word == "true" || word == "1" || word == "enable" || word == "on") {
        return true;
    }
    if (word == "false" || word == "0" || word == "disable" || word == "off") {
        return false;
    }
    return std::nullopt;
}

/// The text of the backup stands on the stack only in here.
[[gnu::noinline]] bool store_typed(settings::Settings& settings, Id id, std::string_view word) {
    OneSetting backup;
    const std::string_view text = backup.write(settings::row_of(id), word);
    if (text.empty()) {
        return false;
    }
    const settings::RestoreOutcome outcome = settings::restore_backup(settings, text, {});
    return outcome.refusal == settings::Refusal::None && !outcome.skipped[settings::index_of(id)];
}

std::string_view shown_setting(Id id, const settings::Value& value, control::NumberBuffer& buffer) {
    if (const auto* const text = std::get_if<std::string_view>(&value)) {
        return is_secret(id) && !text->empty() ? "(not shown)" : *text;
    }
    if (const auto* const flag = std::get_if<bool>(&value)) {
        return *flag ? "true" : "false";
    }
    if (const auto* const number = std::get_if<float>(&value)) {
        return control::write_number(static_cast<double>(*number), control::Digits::Float, buffer);
    }
    const auto* const whole = std::get_if<std::int32_t>(&value);
    const std::int32_t number = whole != nullptr ? *whole : std::get<std::uint8_t>(value);
    return control::write_number(number, control::Digits::All, buffer);
}

}  // namespace ot3::app
