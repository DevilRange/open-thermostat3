#include <doctest/doctest.h>

#include <array>
#include <cstdint>
#include <set>
#include <string>
#include <string_view>

#include "ot3/settings_checks.h"
#include "ot3/settings_config.h"

namespace {

using namespace ot3::settings;

const std::string kSomeHash(kPasswordHashLength, 'a');

/// What a request may hold for a setting: for each type a value that is allowed and not the default.
constexpr std::array kValues = {"true", "false", "1", "2", "0.5", "12", "20", "30", "60", "\"ab\"", "\"mqtt\""};

/// True if `/save-config` changes this setting, or takes the password for it, when the name comes with one of the
/// values.
bool is_taken(Id id, std::string_view name) {
    for (const std::string_view value : kValues) {
        Settings settings;
        REQUIRE(settings.set(Id::WebAuthHash, std::string_view(kSomeHash)));  // without one the login stays off
        const std::uint32_t before = settings.revision();
        const std::string body = "{\"" + std::string(name) + "\":" + std::string(value) + "}";
        const ConfigOutcome outcome = save_config(settings, body, {});
        if (settings.changed_since(id, before) || (id == Id::WebAuthHash && outcome.new_password.has_value())) {
            return true;
        }
    }
    return false;
}

/// True if `/save-config` does anything with the name.
bool is_known(std::string_view name) {
    for (const std::string_view value : kValues) {
        Settings settings;
        const std::uint32_t before = settings.revision();
        const std::string body = "{\"" + std::string(name) + "\":" + std::string(value) + "}";
        const ConfigOutcome outcome = save_config(settings, body, {});
        if (settings.revision() != before || !outcome.not_taken.names().empty()) {
            return true;
        }
    }
    return false;
}

TEST_CASE("the name of every setting is the one that /save-config takes, else its storage key; no name twice") {
    std::set<std::string_view> names;
    int taken = 0;
    for (const Row& row : kTable) {
        const std::string_view name = config_name(row.id);
        CAPTURE(row.key);
        CAPTURE(name);
        CHECK(names.insert(name).second);
        if (is_taken(row.id, name)) {
            ++taken;
        } else {
            CHECK(name == row.key);
            CHECK_FALSE(is_known(name));
        }
    }
    CHECK(taken > 70);
    CHECK(config_name(Id::ChLimit) == "chMax");
    CHECK(config_name(Id::HeatSensFail) == "heatOnSensorFailure");
    CHECK(config_name(Id::WebAuthHash) == "webAuthPass");
    CHECK(config_name(Id::Schedule) == "schedule");
}

}  // namespace
