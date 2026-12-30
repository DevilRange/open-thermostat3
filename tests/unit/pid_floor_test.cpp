// The setting of F10 (docs/features/F10-pid-floor.md): how `pidFloor` comes in, is kept and goes out.
#include <doctest/doctest.h>

#include <limits>
#include <string>

#include "memory_storage.h"
#include "ot3/settings_backup.h"
#include "ot3/settings_config.h"
#include "ot3/settings_requests.h"
#include "ot3/settings_storage.h"

namespace {

using namespace ot3::settings;
using ot3::test::FlashInMemory;

struct Case {
    const char* sent;
    float kept_c;
    bool is_taken;
};

constexpr float kBeforeC = 37.0F;
constexpr Case kCases[] = {
    {"0", 0.0F, true},         {"5", 0.0F, true},         {"9.9", 0.0F, true},         {"10", 10.0F, true},
    {"40.5", 40.5F, true},     {"60", 60.0F, true},       {"-0.0", 0.0F, true},        {"-1", kBeforeC, false},
    {"60.5", kBeforeC, false}, {"1e39", kBeforeC, false}, {"\"40\"", kBeforeC, false}, {"true", kBeforeC, false},
};

TEST_CASE("F10: a floor below 10 is none, one outside 0 to 60 is ignored") {
    for (const Case& run : kCases) {
        CAPTURE(run.sent);
        const std::string body = std::string(R"({"pidFloor":)") + run.sent + "}";
        Settings settings;
        settings.set<Id::PidFloor>(kBeforeC);
        CHECK(save_config(settings, body, {}).refusal == Refusal::None);
        CHECK(settings.get<Id::PidFloor>() == run.kept_c);

        settings.set<Id::PidFloor>(kBeforeC);
        const RestoreOutcome outcome = restore_backup(settings, body, {});
        CHECK(settings.get<Id::PidFloor>() == run.kept_c);
        CHECK(outcome.skipped[index_of(Id::PidFloor)] != run.is_taken);
    }
}

TEST_CASE("F10: a storage of the original has no floor, a stored one comes back, an impossible one is none") {
    struct Stored {
        float value_c;
        float loaded_c;
        bool usable;
    };
    FlashInMemory storage;
    Settings settings;
    CHECK(load_settings(settings, storage, {}).none());
    CHECK(settings.get<Id::PidFloor>() == 0.0F);
    for (const auto& [value_c, loaded_c, usable] :
         {Stored{37.0F, 37.0F, true}, Stored{5.0F, 0.0F, true}, Stored{61.0F, 0.0F, false},
          Stored{std::numeric_limits<float>::quiet_NaN(), 0.0F, false}}) {
        CAPTURE(value_c);
        storage.ours.put("pidFloor", value_c);
        Settings restarted;
        CHECK(load_settings(restarted, storage, {}).none() == usable);
        CHECK(restarted.get<Id::PidFloor>() == loaded_c);
    }
}

}  // namespace
