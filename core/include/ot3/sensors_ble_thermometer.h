#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

#include "ot3/sensor_deviations.h"
#include "ot3/sensors_ble_connection.h"
#include "ot3/sensors_ble_packet.h"
#include "ot3/sensors_ble_repetition.h"
#include "ot3/sensors_ble_statistics.h"

namespace ot3::sensors {

/// The Bluetooth thermometer as a room temperature source (spec 05b, sections 3 and 7). One task owns it. It starts
/// switched off and without an address.
///
/// Broadcast: hand every packet to receive().
/// Connection: when read_is_due(), start_read(); after each step that worked read_step_done(); at the end either
/// read_finished() with the value, or read_failed(), also when read_has_timed_out(). Close the connection as soon as
/// schedule().is_cut(); that too is a failed read, unless the value came first.
class BleThermometer {
public:
    explicit BleThermometer(const SensorDeviations& deviations)
        : deviations_(deviations), schedule_(deviations.unplanned_read_is_due) {}

    /// The address from the settings; the same one again changes nothing. False if it is invalid because it does not
    /// have 17 characters: then there is no address, the source is not ready, and no read follows.
    [[nodiscard]] bool set_address(std::uint32_t now_ms, std::string_view address);
    /// The source is chosen, or another one is.
    void set_enabled(std::uint32_t now_ms, bool is_enabled);
    /// The user searches for thermometers. This ends connected mode, and stock packets do not start it meanwhile.
    void start_scan();
    void end_scan() { is_scanning_ = false; }

    /// To be called in every pass, also while the source is not chosen.
    void update(std::uint32_t now_ms);

    /// Takes a packet of any device. True if it gave new values.
    [[nodiscard]] bool receive(std::uint32_t now_ms, const Advertisement& advertisement);

    /// The thermometer to connect to: the one whose stock packet started connected mode.
    [[nodiscard]] const BleAddress& peer() const { return peer_; }
    [[nodiscard]] bool read_is_due(std::uint32_t now_ms) const;
    void start_read(std::uint32_t now_ms);
    void read_step_done(std::uint32_t now_ms) { schedule_.next_step(now_ms); }
    [[nodiscard]] bool read_has_timed_out(std::uint32_t now_ms) const { return schedule_.has_timed_out(now_ms); }
    /// The value of the characteristic, unchecked. False if it was refused, which is a failed read, or if the
    /// address was changed or emptied meanwhile.
    [[nodiscard]] bool read_finished(std::uint32_t now_ms, std::span<const std::uint8_t> value, std::int8_t signal_dbm);
    void read_failed(std::uint32_t now_ms);
    /// To be asked in every pass; the caller has to do what it says.
    [[nodiscard]] ReadGuard::Action check_guard(std::uint32_t now_ms);

    /// Empty if there is none or an invalid one.
    [[nodiscard]] std::string_view configured_address() const { return {address_.data(), address_size_}; }

    /// It has something to say. "Ready and not good" is a failed sensor.
    [[nodiscard]] bool is_ready() const;
    /// The value can be trusted now.
    [[nodiscard]] bool is_good(std::uint32_t now_ms) const;
    /// It has failed because it only repeats its last packet (B161). Taking the battery out and putting it in again may
    /// help.
    [[nodiscard]] bool repeats_itself() const;

    /// The last values, also after another address was chosen; all 0 before the first ones. Ask is_ready() first.
    [[nodiscard]] const ThermometerValues& values() const { return values_; }
    [[nodiscard]] std::int8_t rssi_dbm() const { return rssi_dbm_; }
    [[nodiscard]] std::uint32_t age_ms(std::uint32_t now_ms) const;
    /// For the log: the temperature of the first packet or read that was refused as impossible since the last good
    /// one. Each is given only once, so ask after every packet and read.
    [[nodiscard]] std::optional<float> take_refused_temperature();
    [[nodiscard]] const ReceptionStatistics& statistics() const { return statistics_; }
    [[nodiscard]] const ReadSchedule& schedule() const { return schedule_; }

private:
    void store_address(std::string_view address);
    /// The packet has values that count.
    [[nodiscard]] bool is_value(std::uint32_t now_ms, const ThermometerPacket& packet) const;
    /// False for a temperature that no room has.
    [[nodiscard]] bool is_possible(const ThermometerValues& news) const;
    void note_refused(const ThermometerValues& news);
    /// The last value is not older than its age limit.
    [[nodiscard]] bool is_young(std::uint32_t now_ms) const;
    void wait_for_value(std::uint32_t now_ms);
    [[nodiscard]] std::uint32_t age_limit_ms() const;
    void take(std::uint32_t now_ms, std::uint8_t counter, const ThermometerValues& news, std::int8_t signal_dbm);

    SensorDeviations deviations_;
    ReceptionStatistics statistics_;
    ReadSchedule schedule_;
    ReadGuard guard_;
    RepetitionWatch repetition_;
    ThermometerValues values_;
    BleAddress peer_;
    BleAddressText address_{};
    std::size_t address_size_ = 0;
    std::uint32_t chosen_ms_ = 0;     // when the source or its address was chosen
    std::optional<float> refused_c_;  // for the log, until it is taken
    std::int8_t rssi_dbm_ = 0;
    PacketKind last_kind_ = PacketKind::Ignored;  // where the last value came from; Stock: a connection
    bool is_enabled_ = false;
    bool is_scanning_ = false;
    bool is_silent_ = false;       // the last value is older than any limit
    bool never_answered_ = false;  // no value came in time after the choice
    bool drops_value_ = false;     // the read under way is one of the address before
    bool has_refused_ = false;     // an impossible temperature since the last good one
};

}  // namespace ot3::sensors
