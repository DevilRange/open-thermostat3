#include "ot3/board/stm_link.h"

#include <driver/uart.h>
#include <esp_err.h>
#include <esp_sleep.h>

#include <algorithm>

#include "gpio_setup.h"
#include "ot3/board/pins.h"
#include "ot3/board/require.h"
#include "ot3/board/time.h"
#include "ot3/stm_frame.h"

namespace ot3::board {
namespace {

constexpr uart_port_t kUart = UART_NUM_1;
constexpr int kBaudRate = 200'000;
constexpr int kBufferBytes = 256;
constexpr std::uint32_t kLinesWaitMs = 150;  // longer than the display needs to wake
constexpr std::uint32_t kSendWaitMs = 100;

}  // namespace

void StmLink::start() {
    const Lock::Use lines = lines_.take();
    configure_pin(pins::kPanelSelect, GPIO_MODE_OUTPUT);
    set_pin(pins::kPanelSelect, true);  // from now on the panel ignores what happens on the two lines
    configure_uart();
    configure_control_pins();
    configure_wake_up();
    sending_.create("stm32-tx");
    receiving_.create("stm32-rx");
    released_ms_ = now_ms();
    is_released_ = true;
}

std::optional<std::uint32_t> StmLink::released_ms() const {
    return is_released_ ? std::optional(released_ms_) : std::nullopt;
}

void StmLink::configure_uart() const {
    // NOLINTNEXTLINE(bugprone-invalid-enum-default-initialization): every one of them is set below
    uart_config_t config{};
    config.baud_rate = kBaudRate;
    config.data_bits = UART_DATA_8_BITS;
    config.parity = UART_PARITY_DISABLE;
    config.stop_bits = UART_STOP_BITS_1;
    config.flow_ctrl = UART_HW_FLOWCTRL_DISABLE;
    config.source_clk = UART_SCLK_DEFAULT;
    require(uart_param_config(kUart, &config));
    require(uart_set_pin(kUart, pins::kStmTransmit, pins::kStmReceive, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));
    keep_lines_in_sleep();
    require(uart_driver_install(kUart, kBufferBytes, kBufferBytes, 0, nullptr, 0));
}

void StmLink::keep_lines_in_sleep() const {
    require(gpio_sleep_sel_dis(pins::kStmTransmit));
    require(gpio_sleep_sel_dis(pins::kStmReceive));
    if (control_lines_in_sleep_) {
        require(gpio_sleep_sel_dis(pins::kStmBootSelect));
        require(gpio_sleep_sel_dis(pins::kStmReset));
    }
}

/// Each level before its direction, unlike the original: a pin that becomes an output with the level that it had before
/// would pull the reset line down for a moment. And the start mode first, so that it is low whenever a reset ends. The
/// STM32 runs on through a restart of the ESP32.
void StmLink::configure_control_pins() {
    set_pin(pins::kStmBootSelect, false);
    require(gpio_set_direction(pins::kStmBootSelect, GPIO_MODE_OUTPUT));
    set_pin(pins::kStmReset, true);
    require(gpio_set_direction(pins::kStmReset, GPIO_MODE_OUTPUT_OD));
}

void StmLink::configure_wake_up() {
    require(uart_set_wakeup_threshold(kUart, kEdgesToWakeUp));
    require(esp_sleep_enable_uart_wakeup(kUart));
    keep_lines_in_sleep();
    require(gpio_set_pull_mode(pins::kStmReceive, GPIO_PULLUP_ONLY));
    // First the low level, then the falling edge: gpio_wakeup_enable() keeps the level a second time in the low-power
    // part of the chip, which gpio_set_intr_type() does not touch. The other way round the interrupt would fire without
    // end while the line is low (docs/hardware-connections.md, S2).
    require(gpio_wakeup_enable(pins::kStmReceive, GPIO_INTR_LOW_LEVEL));
    require(esp_sleep_enable_gpio_wakeup());
    require(gpio_set_intr_type(pins::kStmReceive, GPIO_INTR_NEGEDGE));
    require(gpio_isr_handler_add(pins::kStmReceive, &StmLink::on_falling_edge, this));
    require(gpio_intr_enable(pins::kStmReceive));
}

bool StmLink::send(std::span<const std::uint8_t> frame) {
    const Lock::Use lines = lines_.take_within(kLinesWaitMs);
    return lines && write(frame);
}

bool StmLink::ask_boiler(std::span<const std::uint8_t> frame) {
    const Lock::Use lines = lines_.take_within(kLinesWaitMs);
    if (!lines) {
        return false;
    }
    portENTER_CRITICAL(&answer_guard_);
    open_answer_.asked(now_ms());
    portEXIT_CRITICAL(&answer_guard_);
    return write(frame);
}

void StmLink::take_note_of_answer(bool by_boiler) {
    portENTER_CRITICAL(&answer_guard_);
    open_answer_.answered(by_boiler);
    portEXIT_CRITICAL(&answer_guard_);
}

bool StmLink::answer_is_due() {
    portENTER_CRITICAL(&answer_guard_);
    const bool due = open_answer_.is_due(now_ms());
    portEXIT_CRITICAL(&answer_guard_);
    return due;
}

bool StmLink::write(std::span<const std::uint8_t> frame) {
    sending_.hold();
    const int taken = uart_write_bytes(kUart, frame.data(), frame.size());
    static_cast<void>(uart_wait_tx_done(kUart, pdMS_TO_TICKS(kSendWaitMs)));
    sending_.release();
    return taken >= 0 && static_cast<std::size_t>(taken) == frame.size();
}

std::span<const std::uint8_t> StmLink::receive(std::span<std::uint8_t> buffer) {
    const Lock::Use receiver = receiver_.take_within(0);
    if (!receiver) {
        return {};
    }
    std::size_t waiting = 0;
    std::span<const std::uint8_t> received;
    if (uart_get_buffered_data_len(kUart, &waiting) == ESP_OK && waiting > 0) {
        const auto wanted = static_cast<std::uint32_t>(std::min(waiting, buffer.size()));
        const int count = uart_read_bytes(kUart, buffer.data(), wanted, 0);
        received = buffer.first(static_cast<std::size_t>(std::max(count, 0)));
    }
    const bool stopped = std::ranges::find(received, link::kFrameStop) != received.end();
    portENTER_CRITICAL(&receive_guard_);
    follow(stopped ? receive_lock_.on_stop_byte() : link::LockAction::None);
    follow(receive_lock_.on_loop(now_ms()));
    portEXIT_CRITICAL(&receive_guard_);
    return received;
}

/// Inside of receive_guard_: outside, a release of the main loop could overtake the hold of the interrupt. Then one
/// hold would be left over and the unit would not sleep again.
void StmLink::follow(link::LockAction action) {
    if (action == link::LockAction::Take) {
        receiving_.hold();
    } else if (action == link::LockAction::Release) {
        receiving_.release();
    }
}

void StmLink::on_falling_edge(void* self) {
    auto& link = *static_cast<StmLink*>(self);
    portENTER_CRITICAL_ISR(&link.receive_guard_);
    link.follow(link.receive_lock_.on_falling_edge(now_ms()));
    portEXIT_CRITICAL_ISR(&link.receive_guard_);
}

}  // namespace ot3::board
