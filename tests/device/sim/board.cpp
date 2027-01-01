#include "sim/board.h"

#include <algorithm>
#include <optional>
#include <span>
#include <stdexcept>
#include <utility>

#include "ot3/sensors_aht20.h"

namespace ot3::sim {
namespace {

Board* active_board = nullptr;

/// Finger of this moment.
std::optional<Finger> touching(const Kernel& kernel, const std::vector<Finger>& fingers) {
    const auto found = std::ranges::find_if(fingers, [&](const Finger& finger) {
        return kernel.now_ms() >= finger.from_ms && kernel.now_ms() < finger.to_ms;
    });
    return found == fingers.end() ? std::nullopt : std::optional(*found);
}

std::uint8_t low(unsigned value) {
    return static_cast<std::uint8_t>(value & 0xFFU);
}
std::uint8_t high(unsigned value) {
    return static_cast<std::uint8_t>(value >> 8U);
}

class Aht20Chip final : public I2cChip {
public:
    explicit Aht20Chip(std::optional<float> room_c) {
        if (room_c.has_value()) {
            constexpr float kSteps = 1'048'576.0F;  // 20 bits for 200 degrees from -50 on
            const auto raw = static_cast<std::uint32_t>(((*room_c + 50.0F) / 200.0F * kSteps) + 0.5F);
            answer_[3] = static_cast<std::uint8_t>((answer_[3] & 0xF0U) | (raw >> 16U));
            answer_[4] = high(raw & 0xFFFFU);
            answer_[5] = low(raw);
            answer_[6] = sensors::aht20_checksum(std::span(answer_).first(6));
        }
    }
    Bytes transfer(std::span<const std::uint8_t> /*written*/, std::size_t wanted) override {
        Bytes answer = answer_;
        answer.resize(wanted);
        return answer;
    }

private:
    Bytes answer_{0x18, 0x73, 0x33, 0x35, 0xAE, 0x14, 0x47};
};

class Gt911Chip final : public I2cChip {
public:
    Gt911Chip(const Kernel& kernel, std::vector<Finger> fingers) : kernel_(kernel), fingers_(std::move(fingers)) {}
    Bytes transfer(std::span<const std::uint8_t> written, std::size_t wanted) override {
        const unsigned address = (written[0] * 256U) + written[1];
        const std::optional<Finger> finger = touching(kernel_, fingers_);
        Bytes answer;
        if (address == 0x8047) {
            answer = {0x00, 0xE0, 0x01, 0xE0, 0x01};
            answer.resize(wanted);
            answer.back() = 0x3E;  // its checksum
        } else if (address == 0x814E) {
            answer = {static_cast<std::uint8_t>(finger ? 0x81 : 0x80)};
        } else if (address == 0x814F && finger) {
            answer = {0x00, low(finger->x), high(finger->x), low(finger->y), high(finger->y), 0x14, 0x00};
        }
        answer.resize(wanted);
        return answer;
    }

private:
    const Kernel& kernel_;
    std::vector<Finger> fingers_;
};

class Ft6xxxChip final : public I2cChip {
public:
    Ft6xxxChip(const Kernel& kernel, std::vector<Finger> fingers) : kernel_(kernel), fingers_(std::move(fingers)) {}
    Bytes transfer(std::span<const std::uint8_t> /*written*/, std::size_t wanted) override {
        Bytes answer;
        if (const std::optional<Finger> finger = touching(kernel_, fingers_)) {
            answer = {1, high(finger->x), low(finger->x), high(finger->y), low(finger->y), 0};
        }
        answer.resize(wanted);
        return answer;
    }

private:
    const Kernel& kernel_;
    std::vector<Finger> fingers_;
};

/// A frame of the STM32 without a checksum: each byte goes out as two half bytes (spec 02, 4.3).
/// `status`: 1 is an answer of the boiler, 3 the time-out of the STM32 (spec 02, 4.2).
Bytes boiler_frame(std::uint32_t word, std::uint8_t status) {
    Bytes frame{0xA0, 0x00, 0x05};
    for (unsigned byte = 0; byte < 4; ++byte) {
        const unsigned value = (word >> (8U * byte)) & 0xFFU;
        frame.push_back(low(value >> 4U));
        frame.push_back(low(value & 0xFU));
    }
    frame.insert(frame.end(), {0x00, status, 0x00, 0x00, 0x00, 0x00, 0x60});
    return frame;
}

/// Of the two sensors on its board, with the values of the recordings.
Bytes sensor_report() {
    return {0xA0, 0x00, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x0A, 0x0F,
            0x0F, 0x07, 0x0F, 0x04, 0x05, 0x07, 0x08, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x60};
}

/// The application keeps the radio for ever, as on the device, so it has to outlive the board of a test.
WifiRadio& new_radio() {
    static std::optional<WifiRadio> radio;
    return radio.emplace();
}

}  // namespace

Board::Board(Kernel& kernel) : kernel_(kernel), wifi_(new_radio()) {
    if (active_board != nullptr) {
        throw std::logic_error("two boards at once");
    }
    active_board = this;
    constexpr double kFirstReportMs = 3'000;
    kernel_.at(kFirstReportMs, [this] { report_sensors(); });
}

Board::~Board() {
    active_board = nullptr;
}

bool Board::is_there() {
    return active_board != nullptr;
}

Board& Board::current() {
    if (active_board == nullptr) {
        throw std::logic_error("no board");
    }
    return *active_board;
}

void Board::connect_aht20(std::optional<float> room_c) {
    connect(0x38, std::make_unique<Aht20Chip>(room_c));
}

void Board::connect_gt911(std::uint8_t address, std::vector<Finger> fingers) {
    connect(address, std::make_unique<Gt911Chip>(kernel_, std::move(fingers)));
}

void Board::connect_ft6xxx(std::vector<Finger> fingers) {
    connect(0x48, std::make_unique<Ft6xxxChip>(kernel_, std::move(fingers)));
}

I2cChip* Board::chip(std::uint16_t address) {
    const auto found = chips_.find(address);
    return found == chips_.end() || kernel_.now_ms() >= i2c_breaks_ms_ ? nullptr : found->second.get();
}

void Board::stm32_receives(std::span<const std::uint8_t> frame) {
    constexpr std::size_t kIdPosition = 2;
    constexpr std::size_t kWordPosition = 3;
    constexpr std::uint8_t kWordForBoiler = 4;
    if (stm32_is_silent() || !uart_connected_) {
        return;
    }
    if (missed_words_ > 0) {
        missed_words_ -= frame.size() > kIdPosition && frame[kIdPosition] == kWordForBoiler ? 1U : 0U;
        return;
    }
    if (runs_boot_loader_) {
        if (const auto answer = boot_loader_.receive(frame); !answer.bytes.empty()) {
            stm32_sends(answer.after_ms, answer.bytes);
        }
        return;
    }
    if (frame.size() <= kIdPosition) {
        return;
    }
    if (frame[kIdPosition] == 1) {
        stm32_sends(5.0, {0xA0, 0x00, 0x02, 0x00, 0x01, 0x00, 0x01, 0x00, 0x01, 0x0E, 0x05,
                          0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x60});
    } else if (frame[kIdPosition] == kWordForBoiler) {
        std::uint32_t word = 0;
        for (unsigned byte = 0; byte < 4; ++byte) {
            const std::size_t place = kWordPosition + (2U * byte);
            word |= ((frame[place] * 16U) + frame[place + 1U]) << (8U * byte);
        }
        words_.push_back(word);
        constexpr std::uint32_t kHeatingBit = 0x0100;
        if (((word >> 16U) & 0xFFU) == 0) {
            heating_is_asked_ = (word & kHeatingBit) != 0;
        }
        constexpr double kTimeOutMs = 1'000.0;
        if (boiler_answers_) {
            stm32_sends(boiler_delay_ms_, boiler_frame(answer_of_boiler(word), 1));
        } else {
            stm32_sends(kTimeOutMs, boiler_frame(0, 3));
        }
    }
}

bool Board::flash_fails(FlashFault now) {
    if (flash_fault_ != now) {
        return false;
    }
    if (flash_fails_once_) {
        flash_fault_ = FlashFault::None;
    }
    return true;
}

void Board::erase_flash_storage() {
    std::erase_if(flash_, [](const auto& entry) { return !entry.first.starts_with("nvs1/"); });
    if (flash_fault_ < FlashFault::OwnArea) {
        flash_fault_ = FlashFault::None;
    }
}

void Board::erase_own_area() {
    std::erase_if(flash_, [](const auto& entry) { return entry.first.starts_with("nvs1/"); });
    if (flash_fault_ == FlashFault::OwnAreaUnusable) {
        flash_fault_ = FlashFault::None;
    }
}

std::uint32_t Board::answer_of_boiler(std::uint32_t question) {
    constexpr std::uint32_t kReadAck = 4;
    constexpr std::uint32_t kWriteAck = 5;
    constexpr std::uint32_t kUnknownId = 7;
    const auto id = static_cast<std::uint8_t>((question >> 16U) & 0xFFU);
    const auto known = boiler_values_.find(id);
    const auto heating = heating_is_asked_ ? values_while_heating_.find(id) : values_while_heating_.end();
    const bool is_write = ((question >> 28U) & 0x7U) == 1;
    std::uint32_t answer = question & 0x00FFFFFFU;
    if (known == boiler_values_.end()) {
        answer |= kUnknownId << 28U;
    } else if (is_write) {
        answer |= kWriteAck << 28U;
        if (kept_ids_.contains(known->first)) {
            known->second = static_cast<std::uint16_t>(question & 0xFFFFU);
        }
    } else {
        answer = (answer & 0x00FF0000U) | (kReadAck << 28U) |
                 (heating == values_while_heating_.end() ? known->second : heating->second);
    }
    const bool is_odd = (static_cast<unsigned>(__builtin_popcount(answer)) & 1U) != 0;
    return is_odd ? answer | 0x80000000U : answer;
}

bool Board::stm32_is_silent() const {
    constexpr double kStartMs = 1'000.0;
    const double runs_ms = kernel_.now_ms() - stm32_started_ms_;
    const bool hangs = stm32_hangs_after_ms_ && (runs_ms < kStartMs || runs_ms >= *stm32_hangs_after_ms_);
    return !stm32_answers_ || hangs;
}

/// Every 5 s, from 3 s on: temperature and brightness of the sensors on its board, here those of the recordings.
void Board::report_sensors() {
    constexpr double kPeriodMs = 5'000;
    if (!stm32_is_silent() && sensors_report_ && !runs_boot_loader_) {
        arrive(sensor_report());
    }
    kernel_.at(kernel_.now_ms() + kPeriodMs, [this] { report_sensors(); });
}

void Board::flood_from_stm32(double from_ms, double to_ms, double bytes_per_s) {
    if (from_ms >= to_ms) {
        return;
    }
    kernel_.at(from_ms, [this, from_ms, to_ms, bytes_per_s] {
        const Bytes report = sensor_report();
        arrive(report);
        flood_from_stm32(from_ms + (static_cast<double>(report.size()) * 1'000.0 / bytes_per_s), to_ms, bytes_per_s);
    });
}

std::uint32_t Board::open_flash_namespace(const std::string& name) {
    handles_.push_back(name);
    return static_cast<std::uint32_t>(handles_.size());
}

void Board::set_pin(int gpio, bool high) {
    constexpr int kStmReset = 13;
    constexpr int kStmBootSelect = 44;
    if (gpio == kStmBootSelect) {
        boot_select_high_ = high;
    } else if (gpio == kStmReset && !high) {
        ++stm32_resets_;
    } else if (gpio == kStmReset) {
        runs_boot_loader_ = boot_select_high_;
        stm32_started_ms_ = stm32_resets_ > 0 ? kernel_.now_ms() : stm32_started_ms_;
    }
}

void Board::stm32_sends(double after_ms, Bytes frame) {
    if (after_ms <= 0.0) {
        arrive(frame);
        return;
    }
    kernel_.at(kernel_.now_ms() + after_ms, [this, start = stm32_resets_, frame = std::move(frame)] {
        if (start == stm32_resets_) {
            arrive(frame);
        }
    });
}

void Board::arrive(const Bytes& frame) {
    if (!uart_connected_) {
        kernel_.record("test_lost_answer");
        return;
    }
    constexpr std::size_t kHardwareBytes = 128;
    for (const std::uint8_t byte : frame) {
        if (uart_buffer_.size() == uart_buffer_bytes_ + kHardwareBytes) {
            uart_buffer_.resize(uart_buffer_bytes_);  // the driver empties the UART when that runs over
        }
        uart_buffer_.push_back(byte);
    }
    if (edge_handler_) {
        edge_handler_();
    }
}

}  // namespace ot3::sim
