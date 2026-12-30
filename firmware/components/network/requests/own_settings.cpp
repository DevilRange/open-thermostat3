#include "own_settings.h"

#include <algorithm>
#include <span>

#include "ot3/json_reader.h"
#include "routes.h"
#include "shown_setting.h"

namespace ot3::network {

using settings::Id;
using settings::Settings;

namespace {

constexpr std::span<const settings::Row> kOwn =
    std::span(settings::kTable).subspan(settings::index_of(Id::OpenWindowEn));
// A text would have to be copied.
static_assert(std::ranges::all_of(kOwn, [](const settings::Row& row) {
    return settings::is_ours(row.id) && settings::type_of(row.id) != settings::Type::Text;
}));

/// Without the two of burner protection (F05) while it is off: they do nothing then, and the page could not show them,
/// so nobody would answer the question.
std::bitset<settings::kCount> to_ask_about(const Settings& settings, const Readings& readings) {
    std::bitset<settings::kCount> back_in_use = readings.own_settings.back_in_use;
    if (settings.get<Id::BurnerProt>() == 0) {
        back_in_use.reset(settings::index_of(Id::BpRest));
        back_in_use.reset(settings::index_of(Id::BpLimit));
    }
    return back_in_use;
}

}  // namespace

void write_pid_floor(JsonPrinter& json, const Settings& settings, const Readings& readings) {
    const bool is_open = settings.is_unset(Id::PidFloor) && readings.own_settings.can_be_stored;
    json.number("pidFloor", is_open ? kUnknown : settings.get<Id::PidFloor>());
}

void write_own_settings(JsonPrinter& json, const Settings& settings, const Readings& readings) {
    const std::bitset<settings::kCount> back_in_use = to_ask_about(settings, readings);
    if (!readings.own_settings.can_be_stored) {
        json.text("extraSettings", "FAILED");
    } else if (back_in_use.any()) {
        json.open_object("backInUse");
        for (const settings::Row& row : kOwn) {
            if (back_in_use[settings::index_of(row.id)]) {
                write_setting(json, settings, {.name = settings::config_name(row.id), .id = row.id});
            }
        }
        json.close_object();
    }
}

OwnSettingsBefore::OwnSettingsBefore(const Settings& settings)
    : unsaved_(settings.unsaved()), ch_min_c_(settings.get<Id::ChMin>()) {
    const std::span<settings::Value> values = values_;
    for (const settings::Row& row : kOwn) {
        values[settings::index_of(row.id) - kFirst] = settings.value(row.id);
        unset_[settings::index_of(row.id)] = settings.is_unset(row.id);
    }
}

std::bitset<settings::kCount> OwnSettingsBefore::put_back(Settings& settings) const {
    std::bitset<settings::kCount> changed;
    for (const settings::Row& row : kOwn) {
        const std::size_t place = settings::index_of(row.id);
        const settings::Value& before = std::span(values_)[place - kFirst];
        changed[place] = settings.value(row.id) != before || settings.is_unset(row.id) != unset_[place];
        if (!changed[place]) {
            continue;
        }
        static_cast<void>(settings.set(row.id, before));  // cannot fail: a value that was in there
        if (unset_[place]) {
            settings.mark_unset(row.id);
        }
        if (!unsaved_[place]) {
            settings.mark_saved(row.id);
        }
    }
    constexpr std::size_t kChMin = settings::index_of(Id::ChMin);
    if (changed[settings::index_of(Id::PidFloor)] && settings.get<Id::ChMin>() != ch_min_c_) {
        changed.set(kChMin);
        settings.set<Id::ChMin>(ch_min_c_);
        if (!unsaved_[kChMin]) {
            settings.mark_saved(Id::ChMin);
        }
    }
    return changed;
}

void note_lost(const std::bitset<settings::kCount>& lost, settings::NotTaken& not_taken) {
    for (const settings::Row& row : settings::kTable) {
        if (lost[settings::index_of(row.id)]) {
            // NOLINTNEXTLINE(bugprone-suspicious-stringview-data-usage): all names are literals
            not_taken.note(settings::config_name(row.id).data(), {.type = JsonValue::Type::Flag}, false);
        }
    }
}

Answer answer_own_settings(const Job& job) {
    const JsonBody body = body_of(job, JsonReading::SlipsAllowed);
    if (const std::optional<Answer> refusal = refuse_broken(job, body)) {
        return *refusal;
    }
    const JsonValue reset = find_member(body, "reset");
    if (reset.type != JsonValue::Type::Null && !flag_of(reset).has_value()) {
        return refused(*job.fixes, "reset is not true or false");
    }
    if (!job.main->answer_own_settings(flag_of(reset).value_or(false))) {
        return refused(*job.fixes, "The extra settings of Open Thermostat cannot be saved");
    }
    return {};
}

}  // namespace ot3::network
