#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "original_behaviour.h"
#include "ot3/settings_pass.h"
#include "settings_original.h"
#include "sha256.h"
#include "web_requests.h"

namespace ot3::test {

/// All corrections off: the original.
inline constexpr auto kOriginalWeb = all_off<network::WebDeviations>();

class TestCrypto final : public network::Crypto {
public:
    void fill_with_random(std::span<std::uint8_t> target) override {
        for (std::uint8_t& byte : target) {
            state_ = (state_ * 1'103'515'245U) + 12'345U;
            byte = static_cast<std::uint8_t>(state_ >> 16);
        }
    }
    void start_hash() override { message_.clear(); }
    void add_to_hash(std::span<const std::uint8_t> piece) override {
        message_.insert(message_.end(), piece.begin(), piece.end());
    }
    [[nodiscard]] network::Digest finish_hash() override { return sha256(message_); }

private:
    std::uint32_t state_ = 1;
    std::vector<std::uint8_t> message_;
};

/// Nothing is wrong with the storage and the boiler, the heating is off.
inline network::Readings readings_of_a_good_unit() {
    constexpr float kOffTargetC = 10.0F;
    network::Readings readings;
    readings.wifi.is_kept = true;
    readings.own_settings.can_be_stored = true;
    readings.hybrid.modulation_limit_works = true;
    readings.boiler.flow_target_c = kOffTargetC;
    return readings;
}

/// The application: does every job at once.
class TestUnit final : public network::Unit, private network::MainLoop {
public:
    explicit TestUnit(const Deviations& deviations) : sensors_(deviations) {}

    [[nodiscard]] network::Facts facts() const override { return {}; }
    [[nodiscard]] network::Storage storage() const override { return flash; }
    [[nodiscard]] network::StmUpdate update_stm32(std::span<const std::uint8_t> program) override {
        chip_program.assign(program.begin(), program.end());
        holder_during_update = lock.holder();
        return chip_result;
    }
    [[nodiscard]] update::UpdateLock& update_lock() override { return lock; }

    update::UpdateLock lock;
    network::StmUpdate chip_result = network::StmUpdate::Installed;
    std::vector<std::uint8_t> chip_program;  ///< the last one that was to be installed
    update::LockHolder holder_during_update = update::LockHolder::Nobody;

    settings::Settings values;
    network::Readings readings = readings_of_a_good_unit();
    network::Storage flash = network::Storage::Works;
    std::optional<float> integral_set;
    std::uint32_t restart_after_ms = 0;  ///< 0: no restart was asked for
    std::optional<network::Reset> reset_kind;
    std::uint32_t pass_ms = 1000;
    std::optional<schedule::HoldRequest> hold_wanted;
    std::optional<network::HybridAction> hybrid_action;
    std::optional<bool> own_settings_reset;  ///< the answer of the user
    bool scan_started = false;
    bool refuses = false;  ///< integral, holds, actions, searches and the answer about own settings
    [[nodiscard]] control::SettingsPass& sensor_pass() { return sensors_; }
    void choose_pushed_sources() {
        sensors_.pushed_room().enable(true);
        sensors_.pushed_outside().enable(true);
    }

    bool is_busy = false;
    int jobs = 0;

private:
    [[nodiscard]] bool carry_out(Call call, void* job) override {
        if (is_busy) {
            return false;
        }
        ++jobs;
        call(job, *this);
        return true;
    }
    [[nodiscard]] settings::Settings& settings() override { return values; }
    [[nodiscard]] control::SettingsPass& sensors() override { return sensors_; }
    void set_room_setpoint(float value_c) override { values.set<settings::Id::RoomSp>(value_c); }
    void ask_display(network::DisplayWish /*wish*/) override {}
    void restart(std::uint32_t after_ms) override { restart_after_ms = after_ms; }
    void reset(network::Reset what) override { reset_kind = what; }
    [[nodiscard]] std::uint32_t now_ms() override { return pass_ms; }
    void read(network::Readings& target) override { target = readings; }
    [[nodiscard]] bool set_integral(float value) override {
        if (!refuses) {
            integral_set = value;
        }
        return !refuses;
    }
    [[nodiscard]] settings::Refusal hold(const schedule::HoldRequest& wanted) override {
        if (!refuses) {
            hold_wanted = wanted;
        }
        return refuses ? settings::Refusal::NoHold : settings::Refusal::None;
    }
    [[nodiscard]] bool act_on_hybrid(network::HybridAction action) override {
        if (!refuses) {
            hybrid_action = action;
        }
        return !refuses;
    }
    [[nodiscard]] bool answer_own_settings(bool reset) override {
        if (!refuses) {
            own_settings_reset = reset;
        }
        return !refuses;
    }
    [[nodiscard]] bool own_settings_are_stored() override { return readings.own_settings.can_be_stored; }
    [[nodiscard]] bool start_bluetooth_scan() override {
        scan_started = !refuses;
        return !refuses;
    }
    void read(mqtt::LiveValues& /*target*/) override {}
    void take_integral_message(std::string_view /*text*/) override {}
    [[nodiscard]] std::string_view integral_to_send(std::span<char> /*buffer*/) override { return {}; }
    [[nodiscard]] std::span<const link::TrafficEntry> traffic_log() override { return {}; }
    void drop_traffic_log(std::size_t /*entries*/) override {}
    void burner_sensors_are_gone() override {}

    control::SettingsPass sensors_;
};

}  // namespace ot3::test
