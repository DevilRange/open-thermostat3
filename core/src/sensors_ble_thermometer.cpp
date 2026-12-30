#include "ot3/sensors_ble_thermometer.h"

#include <algorithm>
#include <optional>
#include <utility>

#include "ot3/elapsed.h"
#include "ot3/sensor_rules.h"

namespace ot3::sensors {

namespace {

constexpr std::uint32_t kLongestLimitMs = 480'000;  // of all age limits (spec 05b, 7.4)

/// What a read gives if the sensor chip has not answered (B162).
bool is_empty(const ThermometerValues& values) {
    return values.temperature_c == 0.0F && values.humidity_percent == 0;
}

}  // namespace

bool BleThermometer::set_address(std::uint32_t now_ms, std::string_view address) {
    const bool is_valid = address.size() == address_.size();
    const std::string_view wanted = is_valid ? address : std::string_view();
    if (wanted == configured_address()) {
        return is_valid;
    }
    store_address(wanted);
    wait_for_value(now_ms);
    statistics_.forget_last_time();
    drops_value_ = schedule_.step() != ReadStep::None;
    if (is_valid) {  // an invalid one leaves counts, connected mode and handles alone (spec 05b, 7.5)
        statistics_.clear_counts();
        schedule_.switch_off();
        schedule_.forget_handles();
    }
    return is_valid;
}

void BleThermometer::store_address(std::string_view address) {
    address_size_ = address.copy(address_.data(), address_.size());
}

void BleThermometer::set_enabled(std::uint32_t now_ms, bool is_enabled) {
    if (is_enabled != is_enabled_) {
        is_enabled_ = is_enabled;
        wait_for_value(now_ms);
        schedule_.switch_off();
    }
}

void BleThermometer::wait_for_value(std::uint32_t now_ms) {
    statistics_.start_again();
    repetition_.start_again();
    chosen_ms_ = now_ms;
    never_answered_ = false;
    has_refused_ = false;
    refused_c_.reset();
}

void BleThermometer::start_scan() {
    is_scanning_ = true;
    schedule_.switch_off();
}

void BleThermometer::update(std::uint32_t now_ms) {
    constexpr std::uint32_t kStartLimitMs = 180'000;  // spec 05b, section 3
    schedule_.update(now_ms);
    if (statistics_.has_value()) {
        is_silent_ = is_silent_ || age_ms(now_ms) > kLongestLimitMs;
    } else if (is_enabled_) {
        never_answered_ = never_answered_ || elapsed_ms(now_ms, chosen_ms_) > kStartLimitMs;
    }
}

bool BleThermometer::receive(std::uint32_t now_ms, const Advertisement& advertisement) {
    if (!is_enabled_ || !is_configured(advertisement.sender, configured_address())) {
        return false;
    }
    const ThermometerPacket packet = read_packet(advertisement, deviations_);
    if (packet.kind == PacketKind::Stock && !is_scanning_) {
        schedule_.switch_on();
        peer_ = advertisement.sender;
    }
    if (!is_value(now_ms, packet)) {
        return false;
    }
    if (!is_possible(packet.values)) {
        note_refused(packet.values);
        return false;
    }
    if (packet.kind != last_kind_ && (packet.kind == PacketKind::BtHome || last_kind_ == PacketKind::BtHome)) {
        statistics_.start_new_count();  // each format has a counter of its own
        repetition_.start_again();
    }
    last_kind_ = packet.kind;
    repetition_.packet_arrived(now_ms, packet, is_silent_);
    take(now_ms, packet.counter, packet.values, advertisement.rssi_dbm);
    return true;
}

/// Two formats of one thermometer are never mixed: BTHome counts only if the custom format is not there.
bool BleThermometer::is_value(std::uint32_t now_ms, const ThermometerPacket& packet) const {
    if (packet.is_empty && deviations_.empty_value_is_none) {
        return false;
    }
    const bool is_bthome_in_use = last_kind_ == PacketKind::BtHome || !statistics_.has_value() || !is_young(now_ms);
    return packet.kind == PacketKind::Custom || (packet.kind == PacketKind::BtHome && is_bthome_in_use);
}

bool BleThermometer::is_possible(const ThermometerValues& news) const {
    return !deviations_.ble_range_checked || control::contains(control::kReportedRange, news.temperature_c);
}

void BleThermometer::note_refused(const ThermometerValues& news) {
    if (!has_refused_) {
        has_refused_ = true;
        refused_c_ = news.temperature_c;
    }
}

std::optional<float> BleThermometer::take_refused_temperature() {
    return std::exchange(refused_c_, std::nullopt);
}

bool BleThermometer::read_is_due(std::uint32_t now_ms) const {
    return address_size_ != 0 && schedule_.is_due(now_ms);
}

void BleThermometer::start_read(std::uint32_t now_ms) {
    drops_value_ = false;
    schedule_.start(now_ms);
    guard_.read_started(now_ms);
}

bool BleThermometer::read_finished(std::uint32_t now_ms, std::span<const std::uint8_t> value, std::int8_t signal_dbm) {
    const std::optional<ThermometerValues> news = decode_connected_value(value);
    const bool is_nothing = !news.has_value() || (deviations_.empty_value_is_none && is_empty(*news));
    const bool is_refused = !is_nothing && !is_possible(*news);
    if (is_refused && !drops_value_) {  // one of the address before says nothing about this thermometer
        note_refused(*news);
    }
    if (schedule_.step() == ReadStep::None || is_nothing || is_refused) {
        read_failed(now_ms);
        return false;
    }
    guard_.read_ended();
    const bool is_of_other_address = drops_value_ && schedule_.is_cut();
    schedule_.succeed(now_ms, is_of_other_address ? 0 : ReadSchedule::kCloseDelayMs);
    if (drops_value_) {
        return false;
    }
    last_kind_ = PacketKind::Stock;
    repetition_.start_again();
    take(now_ms, schedule_.number(), *news, signal_dbm);
    if (!is_enabled_) {
        statistics_.start_again();  // while the source is off it has no value
    }
    return true;
}

void BleThermometer::read_failed(std::uint32_t now_ms) {
    constexpr std::uint32_t kPauseWithoutValueMs = 2'000;
    constexpr std::uint32_t kPauseWithValueMs = 5'000;
    guard_.read_ended();
    if (schedule_.step() == ReadStep::None) {
        return;
    }
    statistics_.read_failed(schedule_.number());
    schedule_.fail(now_ms, statistics_.has_value() ? kPauseWithValueMs : kPauseWithoutValueMs);
}

ReadGuard::Action BleThermometer::check_guard(std::uint32_t now_ms) {
    const ReadGuard::Action action = guard_.check(now_ms, schedule_.is_on());
    if (action == ReadGuard::Action::RestartStack) {
        schedule_.switch_off();
    }
    return action;
}

bool BleThermometer::is_ready() const {
    return statistics_.has_value() || (never_answered_ && deviations_.silence_from_start_fails);
}

bool BleThermometer::is_good(std::uint32_t now_ms) const {
    return is_young(now_ms) && !repeats_itself();
}

bool BleThermometer::repeats_itself() const {
    return repetition_.is_repeating() && deviations_.repeating_thermometer_fails;
}

bool BleThermometer::is_young(std::uint32_t now_ms) const {
    const bool has_failed_for_good = is_silent_ && deviations_.failure_lasts_until_value;
    return statistics_.has_value() && !has_failed_for_good && age_ms(now_ms) <= age_limit_ms();
}

std::uint32_t BleThermometer::age_ms(std::uint32_t now_ms) const {
    const std::uint32_t value_ms = statistics_.last_value_ms();
    return deviations_.failure_lasts_until_value ? stamp_age_ms(now_ms, value_ms) : elapsed_ms(now_ms, value_ms);
}

std::uint32_t BleThermometer::age_limit_ms() const {
    constexpr std::uint32_t kIntervals = 3;
    constexpr std::uint32_t kShortestLimitMs = 90'000;
    constexpr std::uint32_t kLimitWithConnectionMs = 240'000;
    if (schedule_.is_on()) {
        return kLimitWithConnectionMs;
    }
    // Cannot overflow: the average is the quarter of a number of 32 bits.
    return std::clamp(kIntervals * statistics_.average_interval_ms(), kShortestLimitMs, kLongestLimitMs);
}

void BleThermometer::take(std::uint32_t now_ms, std::uint8_t counter, const ThermometerValues& news,
                          std::int8_t signal_dbm) {
    statistics_.value_arrived(now_ms, counter);
    values_ = news;
    rssi_dbm_ = signal_dbm;
    is_silent_ = false;
    has_refused_ = false;
}

}  // namespace ot3::sensors
