#pragma once

#include <cstddef>
#include <optional>
#include <string_view>

#include "ot3/json_reader.h"
#include "ot3/not_taken.h"
#include "ot3/settings.h"
#include "ot3/settings_deviations.h"
#include "ot3/settings_refusal.h"

/// The fields that `/save-config` and the MQTT command `config` accept (spec 03a, 4.5 and 4.6).
namespace ot3::settings {

/// The value for a setting, if the type of the JSON value fits: true or false for a flag, a whole number that fits for
/// a byte or a whole number, any finite number for a float, a text for a text. No check of the range. A text stands in
/// settings.text_buffer(); if there is no room for it, there is no value.
[[nodiscard]] std::optional<Value> read_value(Settings& settings, Id id, const JsonValue& value);

/// Changes a setting to what read_value has returned.
void take_read_value(Settings& settings, Id id, const Value& value);

/// Both in one step. False if there was no value.
bool take_value(Settings& settings, Id id, const JsonValue& value);

/// What a request contains besides settings; the caller has to act on it.
struct ConfigOutcome {
    Refusal refusal = Refusal::None;
    std::optional<float> integral;  ///< `pidIntegral`: goes to the PID or to the trim of Hybrid
    /// `webAuthPass`, a text that can be read and is not empty: the caller calculates the hash, hands it to
    /// store_password_hash() and ends all sessions.
    std::optional<JsonValue> new_password;
    /// Everything else was taken.
    NotTaken not_taken;
    /// The request switches the login on, but there is no hash yet: store_password_hash() does it.
    bool login_waits = false;
};

/// The longest password of the web page in bytes of UTF-8, escapes resolved. The original logs in with no longer one.
inline constexpr std::size_t kLongestPassword = 241;

/// How a request is read. Missing values are allowed in messages in which every member stands alone: `/save-config`,
/// `/api/set`, `/pid-ierr` and the MQTT command `config`. All others allow the slips only.
[[nodiscard]] JsonReading reading_with(JsonReading allowed, const SettingsDeviations& fixes);
/// True if the JSON text is broken and must not be applied up to the break. For the answer see json_break().
[[nodiscard]] bool is_refused(const JsonBody& body, const SettingsDeviations& fixes);

/// Applies the fields of the JSON object `text`. Unknown fields are ignored, as in the original; for
/// values that are not accepted see ConfigOutcome::not_taken.
[[nodiscard]] ConfigOutcome save_config(Settings& settings, std::string_view text, const SettingsDeviations& fixes);

/// The name of a setting in `/save-config`, or its storage key if that request does not know it. For answers that name
/// settings.
[[nodiscard]] std::string_view config_name(Id id);

/// Stores the hash of `outcome.new_password` and only then switches on a login that waits for it, because a login
/// without a hash locks everybody out. False if it is no hash (see is_password_hash) or could not be stored.
[[nodiscard]] bool store_password_hash(Settings& settings, const ConfigOutcome& outcome, std::string_view hash);

}  // namespace ot3::settings
