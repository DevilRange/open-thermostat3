#include "ot3/board/touch.h"

#include <esp_log.h>

#include <array>

#include "gpio_setup.h"
#include "ot3/board/pins.h"
#include "ot3/board/time.h"
#include "word.h"

namespace ot3::board {
namespace {

constexpr const char* kTag = "touch";
constexpr std::uint8_t kGt911HighAddress = 0x14;
constexpr std::uint8_t kGt911LowAddress = 0x5D;
constexpr std::uint8_t kFt6xxxAddress = 0x48;

constexpr std::uint32_t kFt6xxxResetMs = 10;
constexpr std::uint32_t kFt6xxxStartMs = 500;

}  // namespace

void Touch::search() {
    for (const std::uint8_t address : {kGt911HighAddress, kGt911LowAddress, kFt6xxxAddress}) {
        if (bus_.probe(address)) {
            kind_ = address == kFt6xxxAddress ? Kind::Ft6xxx : Kind::Gt911;
            // A GT911 may have woken up at the other address, by chance. Its reset gives it this one, as in the
            // original.
            address_ = kind_ == Kind::Gt911 ? kGt911LowAddress : address;
            return;
        }
    }
    ESP_LOGE(kTag, "no touch controller answers");
}

void Touch::start() {
    if (kind_ == Kind::Gt911) {
        start_gt911();
    } else if (kind_ == Kind::Ft6xxx) {
        start_ft6xxx();
    }
}

std::optional<TouchPoint> Touch::poll() {
    switch (kind_) {
        case Kind::Gt911:
            return poll_gt911();
        case Kind::Ft6xxx:
            return poll_ft6xxx();
        case Kind::None:
            break;
    }
    return std::nullopt;
}

void Touch::start_ft6xxx() {
    ft6xxx_.add(address_);
    configure_pin(pins::kTouchReset, GPIO_MODE_INPUT);
    configure_pin(pins::kTouchInterrupt, GPIO_MODE_OUTPUT);  // resets this controller
    set_pin(pins::kTouchInterrupt, false);
    wait_ms(kFt6xxxResetMs);
    set_pin(pins::kTouchInterrupt, true);
    wait_ms(kFt6xxxStartMs);
    configure_pin(pins::kTouchInterrupt, GPIO_MODE_INPUT, GPIO_PULLUP_ENABLE);
}

std::optional<TouchPoint> Touch::poll_ft6xxx() {
    constexpr std::array<std::uint8_t, 1> kFirstRegister{0x02};
    constexpr std::uint8_t kCountMask = 0x0F;
    constexpr std::uint8_t kHighMask = 0x0F;  // the bits above are flags
    std::array<std::uint8_t, 6> answer{};     // number of fingers; high and low byte of x and y; pressure
    if (!ft6xxx_.write_then_read(kFirstRegister, answer)) {
        return std::nullopt;
    }
    const auto [count, x_high, x_low, y_high, y_low, pressure] = answer;
    if ((count & kCountMask) == 0) {
        return std::nullopt;
    }
    return TouchPoint{.x = word_of(x_high & kHighMask, x_low), .y = word_of(y_high & kHighMask, y_low)};
}

}  // namespace ot3::board
