#pragma once

#include <doctest/doctest.h>

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "ot3/settings_config.h"
#include "ot3/settings_requests.h"
#include "settings_bench.h"

namespace ot3::test {

using namespace settings;

struct Answer {
    int status = 200;
    std::string text = "OK";
};

/// Sends a request with all corrections switched off.
inline Answer send(Settings& settings, const std::string& url, const std::string& body, const json::Value* changes) {
    if (url == "/save-config") {
        const ConfigOutcome outcome = save_config(settings, body, kAsTheOriginal);
        if (outcome.new_password.has_value() && changes != nullptr) {
            // The caller calculates the hash. Here the one of the vector, because its salt was random.
            REQUIRE(store_password_hash(settings, outcome, (*changes)["webAuthHash"].text()));
        }
        return {};
    }
    if (url == "/upload-config") {
        const RestoreOutcome outcome = restore_backup(settings, body, kAsTheOriginal);
        CHECK(outcome.skipped.none());
        return {.text = std::string(text_of(outcome.refusal))};
    }
    const auto schedule = [](Settings& target, std::string_view text, const SettingsDeviations& fixes) {
        return save_schedule(target, text, fixes).refusal;
    };
    using Request = Refusal (*)(Settings&, std::string_view, const SettingsDeviations&);
    const std::vector<std::pair<std::string, Request>> requests = {
        {"/save-max-mod-level", save_max_modulation},
        {"/save-member-id", save_member_id},
        {"/save-sensor-config", save_sensor_config},
        {"/save-schedule", schedule},
    };
    for (const auto& [name, request] : requests) {
        if (name == url) {
            const Refusal refusal = request(settings, body, kAsTheOriginal);
            return {refusal == Refusal::None ? 200 : 500, std::string(text_of(refusal))};
        }
    }
    FAIL("unknown address " << url);
    return {};
}

/// Compares every setting: `changes` holds the new values of those that were changed after the revision `before`.
inline void check_changes(const Settings& settings, std::uint32_t before, Settings& expected,
                          const json::Value& changes) {
    for (const auto& [key, value] : changes.members()) {
        REQUIRE(expected.load(id_of(key), value_for(id_of(key), value)));
    }
    for (const Row& row : kTable) {
        CAPTURE(row.key);
        CHECK(settings.value(row.id) == expected.value(row.id));
        CHECK(settings.changed_since(row.id, before) == changes.has(row.key));
    }
}

/// Sends the request of a row and compares the answer and every setting.
inline void replay(const json::Value& run) {
    const std::string body = to_json(run["body"]);
    CAPTURE(run["url"].text());
    CAPTURE(to_json(run["before"]));
    CAPTURE(body);
    Settings settings;
    Settings expected;
    for (const auto& [key, value] : run["before"].members()) {
        REQUIRE(settings.set(id_of(key), value_for(id_of(key), value)));
        REQUIRE(expected.set(id_of(key), value_for(id_of(key), value)));
    }
    const std::uint32_t before = settings.revision();
    const Answer answer = send(settings, run["url"].text(), body, &run["changes"]);
    CHECK(answer.status == run["status"].integer<int>());
    CHECK(answer.text == run["text"].text());
    check_changes(settings, before, expected, run["changes"]);
}

}  // namespace ot3::test
