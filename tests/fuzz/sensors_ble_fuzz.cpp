// Any packets, any answers over a connection and any order of choices: the thermometer behind them and the scan list.
// Input: records of time (2 bytes), kind, length, data. The first byte says which fixes are on. Random bytes hardly
// ever form the head of a packet, so three kinds of records have a valid one and only the rest of it is random.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

#include "accepted.h"
#include "fuzz_check.h"
#include "ot3/sensors_ble_scan_list.h"
#include "ot3/sensors_ble_thermometer.h"

namespace {

using ot3::sensors::BleThermometer;
using ot3::sensors::ReadGuard;
using ot3::sensors::ReadStep;
using ot3::sensors::ScanList;
using ot3::test::Accepted;
using ot3::test::require;

using Bytes = std::span<const std::uint8_t>;

Accepted packet_taken("packet with a value taken");
Accepted reading_taken("value read over a connection taken");

constexpr ot3::sensors::BleAddress kAddress = {{0xA4, 0xC1, 0x38, 0x01, 0x02, 0x03}};

/// What a record does. Everything above is a packet of any bytes.
enum Kind : std::uint8_t {
    StartRead,
    StepDone,
    ReadValue,
    ReadFailed,
    SetAddress,
    SetOwnAddress,
    TurnOff,
    TurnOn,
    StartScan,
    EndScan,
    LongPause,
    CustomPacket,
    BtHomePacket,
    StockPacket,
    SamePacketAgain,
    kKinds = 16
};

ot3::sensors::SensorDeviations deviations_of(std::uint8_t switches) {
    return {
        .failure_lasts_until_value = (switches & 1U) != 0,
        .silence_from_start_fails = (switches & 2U) != 0,
        .unplanned_read_is_due = (switches & 4U) != 0,
        .repeating_thermometer_fails = (switches & 8U) != 0,
        .empty_value_is_none = (switches & 16U) != 0,
        .ble_range_checked = (switches & 64U) != 0,
        .reads_bthome = (switches & 32U) != 0,
    };
}

class Bench {
public:
    explicit Bench(std::uint8_t switches)
        : deviations_(deviations_of(switches)), thermometer_(deviations_), list_(deviations_) {
        choose();
    }

    void record(std::uint32_t pause_ms, std::uint8_t kind, Bytes content) {
        constexpr std::uint32_t kLongPauseUnits = 4096;
        now_ms_ += pause_ms * (kind % kKinds == LongPause ? kLongPauseUnits : 1);
        thermometer_.update(now_ms_);
        apply(kind, content);
        if (thermometer_.check_guard(now_ms_) == ReadGuard::Action::RestartStack) {
            require(!thermometer_.schedule().is_on());
        }
        check();
    }

private:
    void choose() {
        require(thermometer_.set_address(now_ms_, "a4:c1:38:01:02:03"));
        thermometer_.set_enabled(now_ms_, true);
    }

    void apply(std::uint8_t kind, Bytes content) {
        switch (kind % kKinds) {
            case StartRead:
                start_read();
                break;
            case StepDone:
                thermometer_.read_step_done(now_ms_);
                break;
            case ReadValue:
                read_value(content);
                break;
            case ReadFailed:
                thermometer_.read_failed(now_ms_);
                break;
            case SetAddress:
                set_address(content);
                break;
            case SetOwnAddress:
                choose();
                break;
            case TurnOff:
                thermometer_.set_enabled(now_ms_, false);
                require(!thermometer_.is_ready() && !thermometer_.is_good(now_ms_));
                break;
            case TurnOn:
                thermometer_.set_enabled(now_ms_, true);
                break;
            case StartScan:
                thermometer_.start_scan();
                list_.clear("a4:c1:38:01:02:03");
                break;
            case EndScan:
                thermometer_.end_scan();
                break;
            case CustomPacket:
                packet(kind, custom_format(content));
                break;
            case BtHomePacket:
                packet(kind, bthome(content));
                break;
            case StockPacket:
                packet(kind, {0x02, 0x01, 0x06, 0x11, 0x16, 0x95, 0xFE, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0});
                break;
            case SamePacketAgain:
                repeat(kind, content);
                break;
            default:
                packet(kind, {content.begin(), content.end()});
                break;
        }
    }

    void start_read() {
        if (thermometer_.read_is_due(now_ms_)) {
            thermometer_.start_read(now_ms_);
            require(!thermometer_.read_is_due(now_ms_));
        }
    }

    void read_value(Bytes content) {
        const bool is_under_way = thermometer_.schedule().step() != ReadStep::None;
        const bool accepted = thermometer_.read_finished(now_ms_, content, -1);
        reading_taken.count_if(accepted);
        require(!accepted || (is_under_way && content.size() >= 5 && thermometer_.age_ms(now_ms_) == 0));
        require(thermometer_.schedule().step() == ReadStep::None);
    }

    void set_address(Bytes content) {
        std::array<char, 32> text{};
        const std::size_t size = std::min(content.size(), text.size());
        std::ranges::transform(content.first(size), text.begin(),
                               [](std::uint8_t byte) { return static_cast<char>(byte); });
        require(thermometer_.set_address(now_ms_, std::string_view(text.data(), size)) == (size == 17));
    }

    static std::vector<std::uint8_t> custom_format(Bytes content) {
        constexpr std::size_t kValues = 9;
        std::vector<std::uint8_t> data = {0x12, 0x16, 0x1A, 0x18, 0x03, 0x02, 0x01, 0x38, 0xC1, 0xA4};
        const Bytes values = content.first(std::min(content.size(), kValues));
        data.insert(data.end(), values.begin(), values.end());
        data.resize(data.front() + 1U);
        return data;
    }

    static std::vector<std::uint8_t> bthome(Bytes content) {
        constexpr std::size_t kHead = 4;
        constexpr std::size_t kMost = 255 - kHead;
        const Bytes objects = content.first(std::min(content.size(), kMost));
        std::vector<std::uint8_t> data = {static_cast<std::uint8_t>(objects.size() + kHead), 0x16, 0xD2, 0xFC, 0x40};
        data.insert(data.end(), objects.begin(), objects.end());
        return data;
    }

    /// Up to 63 times, every 1 to 256 s: the only way to a thermometer that has failed because it repeats itself.
    void repeat(std::uint8_t kind, Bytes content) {
        constexpr int kMostTimes = 64;
        if (content.size() < 2) {
            return;
        }
        const std::vector<std::uint8_t> same = last_;
        for (int count = content[0] % kMostTimes; count > 0; --count) {
            now_ms_ += (content[1] + 1U) * 1'000U;
            thermometer_.update(now_ms_);
            packet(kind, same);
        }
    }

    void packet(std::uint8_t kind, const std::vector<std::uint8_t>& data) {
        last_ = data;
        // In memory of exactly this size, so that reading beyond the end is noticed.
        const std::vector<std::uint8_t> exact(data.begin(), data.end());
        ot3::sensors::Advertisement packet = {.sender = kAddress, .rssi_dbm = -1, .data = exact};
        const bool accepted = thermometer_.receive(now_ms_, packet);
        packet_taken.count_if(accepted);
        const bool is_good = thermometer_.is_good(now_ms_) != thermometer_.repeats_itself();  // one of the two
        require(!accepted || (is_good && thermometer_.age_ms(now_ms_) == 0));
        packet.sender.bytes.back() = kind;
        list_.add(packet);
        require(list_.devices().size() <= ScanList::kMost);
    }

    [[nodiscard]] bool is_allowed(float value_c) const {
        constexpr float kLargestC = 3276.8F;  // BTHome in steps of 0.1 degrees; 327.68 in all other formats
        const bool is_in_range = value_c >= -40.0F && value_c <= 85.0F;
        return deviations_.ble_range_checked ? is_in_range : std::fabs(value_c) <= kLargestC;  // both false for NaN
    }

    void check() {
        const bool is_good = thermometer_.is_good(now_ms_);
        require(is_allowed(thermometer_.values().temperature_c));
        const std::optional<float> refused_c = thermometer_.take_refused_temperature();
        require(!refused_c.has_value() || (deviations_.ble_range_checked && !is_allowed(*refused_c)));
        require(!is_good || thermometer_.is_ready());
        require(!is_good || thermometer_.age_ms(now_ms_) <= 480'000);
        require(!thermometer_.schedule().is_resting(now_ms_) || !thermometer_.read_is_due(now_ms_));
        require(thermometer_.statistics().loss_percent() <= 100);
        require(!ot3::sensors::LossText(thermometer_.statistics()).text().empty());
    }

    std::uint32_t now_ms_ = 0;
    ot3::sensors::SensorDeviations deviations_;
    std::vector<std::uint8_t> last_;
    BleThermometer thermometer_;
    ScanList list_;
};

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    constexpr std::size_t kHeader = 4;
    constexpr std::uint32_t kTimeUnitMs = 16;
    Bytes rest(data, size);
    if (rest.empty()) {
        return 0;
    }
    Bench bench(rest[0]);
    rest = rest.subspan(1);
    while (rest.size() >= kHeader) {
        const std::uint32_t pause_ms = ((std::uint32_t{rest[0]} << 8U) | rest[1]) * kTimeUnitMs;
        const std::size_t length = std::min<std::size_t>(rest[3], rest.size() - kHeader);
        bench.record(pause_ms, rest[2], rest.subspan(kHeader, length));
        rest = rest.subspan(kHeader + length);
    }
    return 0;
}
