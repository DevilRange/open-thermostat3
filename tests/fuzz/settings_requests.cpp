#include "ot3/settings_requests.h"

#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <variant>

#include "accepted.h"
#include "fuzz_check.h"
#include "ot3/json_reader.h"
#include "ot3/room_limits.h"
#include "ot3/settings_backup.h"
#include "ot3/settings_checks.h"
#include "ot3/settings_config.h"
#include "ot3/settings_effects.h"
#include "ot3/storage.h"

namespace {

using namespace ot3::settings;
using ot3::test::Accepted;
using ot3::test::require;
using enum ot3::JsonReading;

Accepted config_taken("configuration that changed a setting taken");
Accepted schedule_taken("schedule taken");
Accepted other_taken("setting changed by a request for modulation, member or sensor");
Accepted backup_restored("backup that changed a setting restored");

struct TextOfSink final : TextSink {
    bool put(std::string_view piece) override {
        text += piece;
        return true;
    }
    std::string text;
};

/// One bit for each fix.
SettingsDeviations switched(unsigned bits) {
    std::array<bool, sizeof(SettingsDeviations)> switches{};
    for (bool& on : switches) {
        on = (bits & 1U) != 0;
        bits >>= 1U;
    }
    return std::bit_cast<SettingsDeviations>(switches);
}

/// What holds after every request, whatever it contains.
void check_rules(const Settings& settings, const SettingsDeviations& fixes) {
    const float room_c = settings.get<Id::RoomSp>();
    const std::uint8_t lowest = settings.get<Id::RoomSpMin>();
    const std::uint8_t highest = settings.get<Id::RoomSpMax>();
    require(!fixes.room_limits_checked || lowest < highest);
    require(!fixes.setpoint_follows_limits || !fixes.finite_numbers_only ||
            room_c == kept_within_room_limits(settings, room_c));
    require(!fixes.long_schedule_refused || settings.get<Id::Schedule>().size() <= ot3::Storage::kLongestText);
    require(!fixes.sensor_address_checked || is_usable(Id::BleSensorAddr, settings.get<Id::BleSensorAddr>(), fixes));
    require(!fixes.backup_checked || !login_is_on(settings, fixes) ||
            is_password_hash(settings.get<Id::WebAuthHash>()));
}

/// Names only for a request that was done, and others only behind five names.
bool is_possible(const NotTaken& not_taken, Refusal refusal, const SettingsDeviations& fixes) {
    constexpr std::size_t kNamed = 5;
    const std::size_t named = not_taken.names().size();
    return (named == 0 || (fixes.left_out_told && refusal == Refusal::None)) &&
           (not_taken.others() == 0 || named == kNamed);
}

}  // namespace

/// The first three bytes switch the fixes, the rest is the body of every request that changes settings.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    constexpr std::size_t kSwitchBytes = 3;
    static_assert(sizeof(SettingsDeviations) <= 8 * kSwitchBytes);
    if (size < kSwitchBytes) {
        return 0;
    }
    const SettingsDeviations fixes = switched(data[0] + (data[1] * 256U) + (data[2] * 65536U));
    const std::string body(data + kSwitchBytes, data + size);
    const auto is_broken = [&](ot3::JsonReading reading) {
        return fixes.broken_json_refused && ot3::json_break({body, reading}).has_value();
    };
    const bool config_refused = is_broken(ot3::JsonReading::MissingValuesAllowed);
    const bool refused = is_broken(ot3::JsonReading::SlipsAllowed);
    require(refused || !config_refused);
    const auto settings = std::make_unique<Settings>();
    const ConfigOutcome outcome = save_config(*settings, body, fixes);
    require((outcome.refusal == Refusal::BrokenJson) == config_refused);
    require(outcome.refusal == Refusal::None || settings->revision() == 0);
    require(is_possible(outcome.not_taken, outcome.refusal, fixes));
    config_taken.count_if(fixes.broken_json_refused && settings->revision() != 0);
    check_rules(*settings, fixes);
    require(!outcome.integral.has_value() || *outcome.integral != 0.0F);
    require(!outcome.login_waits || outcome.new_password.has_value());
    require(!settings->get<Id::WebAuthEn>());  // there is no hash yet
    require(settings->get<Id::HaStatePeriod>() != 0 && settings->get<Id::SensorFailSp>() != 0.0F);
    require(settings->get<Id::RoomSpMin>() >= 5 && settings->get<Id::RoomSpMin>() <= 30);
    require(settings->get<Id::RoomSpMax>() >= 5 && settings->get<Id::RoomSpMax>() <= 30);

    const std::string before_schedule(settings->get<Id::Schedule>());
    using Request = Refusal (*)(Settings&, std::string_view, const SettingsDeviations&);
    const Request schedule_request = [](Settings& target, std::string_view text, const SettingsDeviations& switches) {
        const ScheduleOutcome result = save_schedule(target, text, switches);
        require(is_possible(result.not_taken, result.refusal, switches));
        return result.refusal;
    };
    for (const Request request : {save_max_modulation, save_member_id, save_sensor_config, schedule_request}) {
        const std::uint32_t before = settings->revision();
        const Refusal refusal = request(*settings, body, fixes);
        require(refusal == Refusal::None || settings->revision() == before);
        other_taken.count_if(request != schedule_request && fixes.broken_json_refused &&
                             settings->revision() != before);
        require((refusal == Refusal::BrokenJson) == refused);
    }
    require(settings->get<Id::ModLevel>() >= 0 && settings->get<Id::ModLevel>() <= 100);
    require(settings->get<Id::MemberId>() >= 0 && settings->get<Id::MemberId>() <= 255);
    const ot3::JsonValue::Type sent = ot3::find_member({body, AsTheOriginal}, "skd").type;
    const bool written_anew = sent != ot3::JsonValue::Type::Text && sent != ot3::JsonValue::Type::Null;
    const std::string_view schedule = settings->get<Id::Schedule>();
    require(!(fixes.schedule_checked || written_anew) || schedule == before_schedule ||
            ot3::is_json(schedule, AsTheOriginal));

    schedule_taken.count_if(fixes.schedule_checked && schedule != before_schedule);
    const std::uint32_t before_backup = settings->revision();
    require((restore_backup(*settings, body, fixes).refusal == Refusal::BrokenJson) == refused);
    backup_restored.count_if(fixes.broken_json_refused && settings->revision() != before_backup);
    check_rules(*settings, fixes);
    for (const Row& row : kTable) {
        const Value value = settings->value(row.id);
        const float* number = std::get_if<float>(&value);
        require(!fixes.finite_numbers_only || number == nullptr || std::isfinite(*number));
    }
    TextOfSink backup;
    require(write_backup(*settings, backup));
    require(ot3::is_json(backup.text, AsTheOriginal));
    return 0;
}
