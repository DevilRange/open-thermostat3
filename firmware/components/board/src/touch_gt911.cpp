#include <esp_log.h>

#include <algorithm>
#include <array>
#include <numeric>
#include <span>

#include "gpio_setup.h"
#include "ot3/board/pins.h"
#include "ot3/board/time.h"
#include "ot3/board/touch.h"
#include "word.h"

// The GT911 part of Touch. Registers and order: specs/05e, section 5.
namespace ot3::board {
namespace {

constexpr const char* kTag = "touch";
constexpr int kMaxTries = 6;
constexpr std::uint32_t kPauseMs = 50;
constexpr std::uint32_t kPauseAfterFailureMs = 5000;

constexpr std::uint8_t kStatusReady = 0x80;
constexpr std::uint8_t kCountMask = 0x0F;
constexpr std::uint8_t kMaxPoints = 5;
constexpr std::uint8_t kFirstPointLow = 0x4F;
constexpr std::uint8_t kPointDistance = 8;
constexpr std::size_t kPointBytes = 7;  // number of the finger; low and high byte of x, y and size

constexpr std::size_t kRegisterWriteBytes = 3;  // address with the high byte first, value
using RegisterWrite = std::array<std::uint8_t, kRegisterWriteBytes>;

}  // namespace

void Touch::reset_gt911() {
    constexpr std::uint32_t kResetMs = 10;
    constexpr std::uint32_t kHoldAddressMs = 5;
    configure_pin(pins::kTouchInterrupt, GPIO_MODE_OUTPUT);
    configure_pin(pins::kTouchReset, GPIO_MODE_OUTPUT);
    set_pin(pins::kTouchInterrupt, false);
    set_pin(pins::kTouchReset, false);
    wait_ms(kResetMs);
    set_pin(pins::kTouchInterrupt, false);  // chooses the address 0x5D
    wait_ms(1);
    set_pin(pins::kTouchReset, true);
    wait_ms(kHoldAddressMs);
    set_pin(pins::kTouchInterrupt, false);
    wait_ms(kPauseMs);
    configure_pin(pins::kTouchInterrupt, GPIO_MODE_INPUT);
    wait_ms(kPauseMs);
    set_pin(pins::kTouchReset, true);
    wait_ms(kPauseMs);
}

/// Reads the configuration and writes its checksum again, as the original does.
bool Touch::refresh_gt911_configuration() {
    constexpr std::size_t kConfigurationBytes = 185;
    constexpr std::array<std::uint8_t, 2> kConfigurationStart{0x80, 0x47};
    constexpr RegisterWrite kClearChecksum{0x80, 0xFF, 0x00};
    constexpr RegisterWrite kUseConfiguration{0x81, 0x00, 0x01};
    std::array<std::uint8_t, kConfigurationBytes> configuration{};
    if (!gt911_.write_then_read(kConfigurationStart, configuration)) {
        return false;
    }
    const auto counted = std::span(configuration).first<kConfigurationBytes - 1>();  // without the checksum itself
    const unsigned sum = std::accumulate(counted.begin(), counted.end(), 0U);
    const RegisterWrite checksum{0x80, 0xFF, static_cast<std::uint8_t>(~sum + 1U)};
    for (const RegisterWrite& message : {kClearChecksum, kUseConfiguration, checksum, kUseConfiguration}) {
        static_cast<void>(gt911_.write(message));  // the original does not look at the result
    }
    return true;
}

void Touch::start_gt911() {
    gt911_.add(address_);
    for (int attempt = 0; attempt < kMaxTries; ++attempt) {
        if (attempt > 0) {
            wait_ms(kPauseMs);
            bus_.reset();
            wait_ms(kPauseMs);
        }
        reset_gt911();
        if (refresh_gt911_configuration()) {
            return;
        }
    }
    kind_ = Kind::None;  // never asked again: with a hanging bus every question takes 50 ms
    ESP_LOGE(kTag, "GT911 does not answer after its reset");
    wait_ms(kPauseAfterFailureMs);
}

std::optional<TouchPoint> Touch::poll_gt911() {
    constexpr std::array<std::uint8_t, 2> kStatusRegister{0x81, 0x4E};
    constexpr RegisterWrite kReadyForNext{0x81, 0x4E, 0x00};
    std::array<std::uint8_t, 1> status{};
    std::array<std::uint8_t, kPointBytes> first{};
    bool touched = false;
    if (gt911_.write_then_read(kStatusRegister, status) && (status[0] & kStatusReady) != 0) {
        const auto count = std::min<std::uint8_t>(status[0] & kCountMask, kMaxPoints);
        for (std::uint8_t point = 0; point < count; ++point) {
            const std::array<std::uint8_t, 2> address{
                0x81,
                static_cast<std::uint8_t>(kFirstPointLow + (point * kPointDistance)),
            };
            // The original reads all of them too, although only the first one counts.
            std::array<std::uint8_t, kPointBytes> other{};
            const bool read = gt911_.write_then_read(address, point == 0 ? std::span(first) : std::span(other));
            touched = touched || (point == 0 && read);
        }
    }
    static_cast<void>(gt911_.write(kReadyForNext));
    if (!touched) {
        return std::nullopt;
    }
    const auto [finger, x_low, x_high, y_low, y_high, size_low, size_high] = first;
    return TouchPoint{.x = word_of(x_high, x_low), .y = word_of(y_high, y_low)};
}

}  // namespace ot3::board
