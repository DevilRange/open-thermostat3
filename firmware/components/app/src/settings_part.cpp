#include "settings_part.h"

#include <esp_err.h>
#include <esp_log.h>
#include <nvs_flash.h>

#include "ot3/board/time.h"
#include "ot3/our_entries.h"
#include "ot3/settings_deviations.h"
#include "own_area.h"

namespace ot3::app {
namespace {

constexpr const char* kTag = "settings";
constexpr const char* kNotSaved = "could not be saved";

void log_keys(const std::bitset<settings::kCount>& those, const char* what) {
    for (const settings::Row& row : settings::kTable) {
        if (those[settings::index_of(row.id)]) {
            ESP_LOGE(kTag, "%.*s %s", static_cast<int>(row.key.size()), row.key.data(), what);
        }
    }
}

}  // namespace

void SettingsPart::start_flash() {
    const esp_err_t result = nvs_flash_init();
    flash_works_ = result == ESP_OK;
    if (!flash_works_) {
        ESP_LOGE(kTag, "flash storage: %s", esp_err_to_name(result));
    }
    start_ours();
}

/// Once, also if the flash gets a second try.
void SettingsPart::start_ours() {
    if (ours_work_) {
        return;
    }
    ours_work_ = own_area::start() && ours_.open("ot3", own_area::kPartition);
    if (!ours_work_) {
        ESP_LOGE(kTag, "our own settings have their defaults, changes of them last until the restart");
    }
}

network::Storage SettingsPart::open() {
    if (!flash_works_) {
        return network::Storage::NoFlash;
    }
    return storage_.open("ot-thermostat") ? network::Storage::Works : network::Storage::Closed;
}

void SettingsPart::load() {
    constexpr std::uint32_t kBeforeSecondTryMs = 100;
    state_ = open();
    if (!is_stored()) {
        board::wait_ms(kBeforeSecondTryMs);
        start_flash();
        state_ = open();
    }
    if (is_stored()) {
        log_keys(settings::load_settings(values_, places(), settings::SettingsDeviations{}),
                 "has a stored value that cannot be used");
        if (settings::has_never_heated(places())) {
            settings::set_start_values(values_);
        }
    } else {
        ESP_LOGE(kTag,
                 "the storage cannot be opened: all settings have their defaults, changes last until the restart");
    }
    watch_.emplace(values_);
}

settings::Notice SettingsPart::take_changes(bool learned_curve_given) {
    return watch_.has_value() ? watch_->pass(values_, learned_curve_given) : settings::Notice{};
}

void SettingsPart::reset() {
    settings::reset_as_new(values_, ours_work_);
    was_reset_ = true;
}

void SettingsPart::save_now() {
    if (is_stored()) {
        log_keys(saver_.before_restart(values_, places(), settings::SettingsDeviations{}), kNotSaved);
        if (was_reset_) {
            erase_our_other_entries(ours_);
        }
    } else if (was_reset_) {
        const bool burner_was_told = burner_was_announced();
        ours_.erase_all();
        note_burner_announced(burner_was_told);
    }
}

void SettingsPart::remove_ours() {
    if (!ours_.erase_all()) {
        ESP_LOGW(kTag, "our own settings could not be removed; the vendor's version ignores them");
    }
}

link::CapabilityRecord SettingsPart::capabilities() {
    return {
        .unsupported = static_cast<std::uint32_t>(values_.get<settings::Id::CapUnsup>()),
        .quarantined = static_cast<std::uint32_t>(values_.get<settings::Id::CapQuar>()),
        .identity = static_cast<std::uint16_t>(values_.get<settings::Id::CapKey>()),
        .outside_was_not_zero = read_number<std::uint8_t>(ours_, our_entries::kOutsideSeen).value_or(0) != 0,
        .ch_limit_c = read_number<std::uint8_t>(ours_, our_entries::kChLimit).value_or(0),
    };
}

void SettingsPart::set_capabilities(const link::CapabilityRecord& record) {
    values_.set<settings::Id::CapUnsup>(static_cast<std::int32_t>(record.unsupported));
    values_.set<settings::Id::CapQuar>(static_cast<std::int32_t>(record.quarantined));
    values_.set<settings::Id::CapKey>(record.identity);
    const link::CapabilityRecord stored = capabilities();
    const auto save = [this](std::string_view key, std::uint8_t value) {
        if (!write_number(ours_, key, value)) {
            ESP_LOGE(kTag, "%.*s %s", static_cast<int>(key.size()), key.data(), kNotSaved);
        }
    };
    if (stored.outside_was_not_zero != record.outside_was_not_zero) {
        save(our_entries::kOutsideSeen, static_cast<std::uint8_t>(record.outside_was_not_zero));
    }
    if (stored.ch_limit_c != record.ch_limit_c) {
        save(our_entries::kChLimit, record.ch_limit_c);
    }
}

bool SettingsPart::burner_was_announced() {
    return read_number<std::uint8_t>(ours_, our_entries::kBurnerAnnounced).value_or(0) != 0;
}

void SettingsPart::note_burner_announced(bool was_announced) {
    if (burner_was_announced() == was_announced) {
        return;
    }
    if (!was_announced) {
        ours_.erase(our_entries::kBurnerAnnounced);
    } else if (!write_number(ours_, our_entries::kBurnerAnnounced, std::uint8_t{1})) {
        ESP_LOGE(kTag, "%.*s %s", static_cast<int>(our_entries::kBurnerAnnounced.size()),
                 our_entries::kBurnerAnnounced.data(), kNotSaved);
    }
}

void SettingsPart::erase_everything() {
    was_reset_ = true;
    if (const esp_err_t result = nvs_flash_erase(); result != ESP_OK) {
        ESP_LOGE(kTag, "erasing the flash storage: %s", esp_err_to_name(result));
    }
}

void SettingsPart::save_if_due(std::uint32_t now_ms) {
    if (is_stored()) {
        log_keys(saver_.pass(values_, places(), now_ms, settings::SettingsDeviations{}), kNotSaved);
    }
}

}  // namespace ot3::app
