#include "ot3/update/state_text.h"

#include <array>

#include "ot3/mqtt_text.h"

namespace ot3::update {

namespace {

using mqtt::JsonWriter;

/// In the order of ReturnReason.
constexpr std::array<std::string_view, static_cast<std::size_t>(ReturnReason::User) + 1> kReasons = {
    "", "crash", "stm32", "wifi", "web", "settings", "restarts", "user",
};
/// In the order of Outcome.
constexpr std::array<std::string_view, static_cast<std::size_t>(Outcome::Kept) + 1> kResults = {
    "",
    "confirmed",
    "returned",
    "kept",
};

// Functions marked noinline keep their stack frames apart, so that they do not add up in one.

[[gnu::noinline]] void put_build(JsonWriter& json, const Digest& build) {
    constexpr std::string_view kDigits = "0123456789abcdef";
    std::array<char, 2 * kDigestBytes> digits{};
    for (std::size_t i = 0; i < kDigestBytes; ++i) {
        digits.at(2 * i) = kDigits[build.at(i) / kDigits.size()];
        digits.at((2 * i) + 1) = kDigits[build.at(i) % kDigits.size()];
    }
    json.name("build").text({digits.data(), digits.size()});
}

[[gnu::noinline]] void put_version(JsonWriter& json, const FileFacts& facts) {
    json.open('{');
    json.name("version").text(facts.version.view());
    json.name("built").text(facts.built.view());
    put_build(json, facts.build);
    json.name("vendor").flag(facts.is_vendors);
    json.close('}');
}

[[gnu::noinline]] void put_lost(JsonWriter& json, const Partners& lost) {
    json.name("lost").open('[');
    if (lost.boiler) {
        json.text("boiler");
    }
    if (lost.room) {
        json.text("room");
    }
    json.close(']');
}

/// While the trial goes on there is no result yet, so nothing is told.
[[gnu::noinline]] void put_last(JsonWriter& json, const std::optional<UpdateRecord>& last) {
    if (!last.has_value() || last->outcome == Outcome::Pending) {
        json.null();
        return;
    }
    json.open('{');
    json.name("from").text(last->from.view());
    json.name("to").text(last->to.view());
    put_build(json, last->build);
    json.name("result").text(kResults.at(static_cast<std::size_t>(last->outcome)));
    json.name("reason").text(kReasons.at(static_cast<std::size_t>(last->reason)));
    json.name("seen").flag(last->is_seen);
    if (last->outcome == Outcome::Confirmed && has_any(last->lost)) {
        put_lost(json, last->lost);
    }
    json.close('}');
}

[[gnu::noinline]] void put_versions(JsonWriter& json, const UpdateState& state) {
    json.name("installed");
    put_version(json, state.installed);
    json.name("previous");
    if (state.previous.has_value()) {
        put_version(json, *state.previous);
    } else {
        json.null();
    }
    if (!state.is_previous_known) {
        json.name("looking").flag(true);
    }
    json.name("slot").whole(static_cast<std::int64_t>(state.slot_bytes));
}

/// As soon as all checks are true the version is confirmed, so none is on trial that has passed them.
[[gnu::noinline]] void put_trial(JsonWriter& json, std::uint32_t seconds_left) {
    json.name("trial").whole(seconds_left);
    json.name("passed").flag(seconds_left == 0);
}

}  // namespace

std::string_view state_text(std::span<char, kStateTextBytes> target, const UpdateState& state, bool has_password) {
    JsonWriter json(target);
    json.open('{');
    put_versions(json, state);
    put_trial(json, state.trial_seconds_left);
    json.name("last");
    put_last(json, state.last);
    json.name("rollback").flag(state.returns_by_itself);
    json.name("password").flag(has_password);
    json.close('}');
    return json.result().value_or("{}");
}

std::string_view refusal_text(std::span<char, kStateTextBytes> target, std::string_view code, std::string_view text) {
    JsonWriter json(target);
    json.open('{');
    json.name("error").text(code);
    json.name("text").text(text);
    json.close('}');
    return json.result().value_or("{}");
}

std::string_view accepted_text(std::span<char, kStateTextBytes> target, std::string_view version) {
    JsonWriter json(target);
    json.open('{');
    json.name("ok").flag(true);
    json.name("id").text(version);
    json.close('}');
    return json.result().value_or("{}");
}

}  // namespace ot3::update
