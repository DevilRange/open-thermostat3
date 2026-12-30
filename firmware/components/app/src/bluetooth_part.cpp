#include "bluetooth_part.h"

#include <esp_log.h>

#include "ot3/elapsed.h"
#include "ot3/number_text.h"

namespace ot3::app {
namespace {

constexpr const char* kTag = "bluetooth";

constexpr std::uint32_t kScanMs = 10'000;  // spec 05b, 7.1, with the next two
constexpr std::uint32_t kSearchMs = 30'000;
constexpr std::uint32_t kSearchLimitMs = 31'000;
constexpr std::uint32_t kRetryMs = 1'000;

using Outcome = bluetooth::ThermometerReader::Outcome;
using bluetooth::RadioWatch;
using sensors::ReadStep;

/// The first one in a row: otherwise its loss would look like bad reception.
void log_refused(float temperature_c) {
    constexpr unsigned kDecimals = 2;
    control::NumberBuffer buffer{};
    const std::string_view text = control::write_fixed(temperature_c, kDecimals, buffer).value_or("?");
    ESP_LOGW(kTag, "the thermometer reports %.*s degrees, which is no value", static_cast<int>(text.size()),
             text.data());
}

}  // namespace

void BluetoothPart::set_up() {
    reader_.set_up();
    radio_.set_up();
}

void BluetoothPart::pass(std::uint32_t now_ms, control::RoomSource source, std::string_view address) {
    const bool is_chosen = source == control::RoomSource::Ble;
    choose(now_ms, is_chosen, address);
    take_packets(now_ms);
    thermometer_.update(now_ms);
    freshness_.update(now_ms);
    read_over_connection(now_ms);
    end_search_if_done(now_ms);
    keep_listening(now_ms, is_chosen);
    reset_if_stuck(now_ms, is_chosen);
}

/// The same choice again changes nothing.
void BluetoothPart::choose(std::uint32_t now_ms, bool is_chosen, std::string_view address) {
    const bool is_valid = thermometer_.set_address(now_ms, address);
    if (!thermometer_.statistics().has_last_time()) {
        freshness_ = no_value_yet();  // another address, or none
    }
    thermometer_.set_enabled(now_ms, is_chosen);
    const bool is_invalid = is_chosen && !is_valid;
    if (is_invalid && !told_invalid_) {
        ESP_LOGE(kTag, "Invalid address");
    }
    told_invalid_ = is_invalid;
}

/// At most as many as fit into the queue, so that a flood of packets does not keep the main loop here.
void BluetoothPart::take_packets(std::uint32_t now_ms) {
    for (std::size_t count = 0; count < bluetooth::Radio::kQueueEntries; ++count) {
        const std::optional<bluetooth::Packet> packet = radio_.take_packet();
        if (!packet) {
            return;
        }
        const sensors::Advertisement advertisement = bluetooth::advertisement(*packet);
        note_value(now_ms, thermometer_.receive(now_ms, advertisement));
        if (is_searching()) {
            list_.add(advertisement);
        }
    }
}

void BluetoothPart::note_value(std::uint32_t now_ms, bool has_come) {
    if (has_come) {
        freshness_.value_arrived(now_ms);
    }
    if (const std::optional<float> refused_c = thermometer_.take_refused_temperature()) {
        log_refused(*refused_c);
    }
}

void BluetoothPart::read_over_connection(std::uint32_t now_ms) {
    const Outcome outcome = reader_.outcome();
    const ReadStep step = thermometer_.schedule().step();
    if (step == ReadStep::None) {
        if (thermometer_.read_is_due(now_ms) && radio_.is_ready()) {
            radio_.stop_scan();
            thermometer_.start_read(now_ms);
            const bool has_begun = reader_.begin(ReadStep::Connect, thermometer_.peer());
            watch_.asked(now_ms, RadioWatch::Work::Connection, has_begun);
        }
    } else if (outcome == Outcome::Done && step == ReadStep::ReadValue) {
        const std::int8_t signal_dbm = reader_.signal_dbm();
        note_value(now_ms, thermometer_.read_finished(now_ms, reader_.value(), signal_dbm));
        reader_.close();
    } else if (outcome == Outcome::Failed || thermometer_.schedule().is_cut() ||
               thermometer_.read_has_timed_out(now_ms)) {
        thermometer_.read_failed(now_ms);
        reader_.close();
    } else if (outcome == Outcome::Done) {
        thermometer_.read_step_done(now_ms);
        reader_.begin(thermometer_.schedule().step(), thermometer_.peer());
    }
}

void BluetoothPart::keep_listening(std::uint32_t now_ms, bool is_chosen) {
    if (is_searching()) {
        return;
    }
    if (!is_chosen || thermometer_.schedule().is_on()) {
        radio_.stop_scan();
        return;
    }
    if (radio_.is_scanning() || !radio_.is_ready() || (failed_ms_ && elapsed_ms(now_ms, *failed_ms_) < kRetryMs)) {
        return;
    }
    const bool listens = listen(now_ms, kScanMs);
    if (!listens && !failed_ms_) {
        ESP_LOGE(kTag, "the scan does not start");
    }
    failed_ms_ = listens ? std::nullopt : std::optional(now_ms);
}

bool BluetoothPart::listen(std::uint32_t now_ms, std::uint32_t duration_ms) {
    const bool has_begun = radio_.start_scan(duration_ms);
    watch_.asked(now_ms, RadioWatch::Work::Scan, has_begun);
    return has_begun;
}

void BluetoothPart::reset_if_stuck(std::uint32_t now_ms, bool is_chosen) {
    const bool reads = thermometer_.schedule().is_on();
    const RadioWatch::Notice notice = watch_.pass(now_ms, {
                                                              .is_ready = radio_.is_ready(),
                                                              .is_scanning = radio_.is_scanning(),
                                                              .is_connecting = radio_.is_connecting(),
                                                              .wants_scan = is_searching() || (is_chosen && !reads),
                                                              .wants_connection = reads,
                                                          });
    if (notice.news == RadioWatch::News::ResetNow) {
        ESP_LOGE(kTag, "the radio does not finish what it began, reset %lu", static_cast<unsigned long>(notice.resets));
        radio_.reset();
    } else if (notice.news == RadioWatch::News::WorksAgain) {
        ESP_LOGW(kTag, "the radio works again after %lu resets", static_cast<unsigned long>(notice.resets));
    }
}

bool BluetoothPart::start_search(std::uint32_t now_ms) {
    if (is_searching() || !radio_.is_ready()) {
        return false;
    }
    const bool was_connecting = thermometer_.schedule().step() == ReadStep::Connect;
    thermometer_.start_scan();
    radio_.stop_scan();
    search_listens_ = listen(now_ms, kSearchMs);
    if (!search_listens_ && !was_connecting) {
        thermometer_.end_scan();
        return false;
    }
    list_.clear(thermometer_.configured_address());
    search_started_ms_ = now_ms;
    return true;
}

void BluetoothPart::end_search_if_done(std::uint32_t now_ms) {
    if (!search_started_ms_) {
        return;
    }
    const std::uint32_t started_ms = *search_started_ms_;
    search_listens_ = search_listens_ || listen(now_ms, kSearchMs);
    const bool has_ended = search_listens_ && !radio_.is_scanning();
    // The web page starts a search in the middle of a pass, so later than `now_ms`.
    const bool takes_too_long = stamp_age_ms(now_ms, started_ms) > kSearchLimitMs;
    if (!has_ended && !takes_too_long) {
        return;
    }
    radio_.stop_scan();
    thermometer_.end_scan();
    search_started_ms_.reset();
}

control::SensorReading BluetoothPart::reading(std::uint32_t now_ms) const {
    return {
        .ready = thermometer_.is_ready(),
        .good = thermometer_.is_good(now_ms),
        .value_c = thermometer_.values().temperature_c,
    };
}

void BluetoothPart::show(screen::View& view) {
    const std::span<const sensors::FoundThermometer> devices = found();
    const std::span<sensors::BleAddressText> texts(address_texts_);
    const std::span<std::string_view> shown(shown_addresses_);
    for (std::size_t index = 0; index < devices.size(); ++index) {
        texts[index] = sensors::to_text(devices[index].address);
        shown[index] = {texts[index].data(), texts[index].size()};
    }
    view.bluetooth.is_scanning = is_searching();
    view.bluetooth.found = shown.first(devices.size());
    const sensors::ThermometerValues& values = thermometer_.values();
    view.system.bluetooth_sensor = {
        .signal_dbm = thermometer_.rssi_dbm(),
        .battery_mv = values.battery_mv,
        .battery_percent = values.battery_percent,
        .packet_loss_percent = static_cast<std::uint8_t>(thermometer_.statistics().loss_percent()),
    };
}

}  // namespace ot3::app
