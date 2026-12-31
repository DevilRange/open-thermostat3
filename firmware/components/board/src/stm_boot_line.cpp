// The part of StmLink that talks to the boot loader in the ROM of the STM32. Order and times: specs/05e, section 6.
#include <driver/uart.h>

#include <algorithm>

#include "gpio_setup.h"
#include "ot3/board/pins.h"
#include "ot3/board/require.h"
#include "ot3/board/stm_link.h"
#include "ot3/board/time.h"

namespace ot3::board {
namespace {

constexpr uart_port_t kUart = UART_NUM_1;
constexpr int kBaudRate = 115'200;
constexpr int kReceiveBufferBytes = 2'048;
constexpr std::uint32_t kSendWaitMs = 100;
constexpr std::uint32_t kResetMs = 100;
constexpr std::uint32_t kStartMs = 500;

void wait_until_sent() {
    static_cast<void>(uart_wait_tx_done(kUart, pdMS_TO_TICKS(kSendWaitMs)));
}

void pulse_reset() {
    set_pin(pins::kStmReset, false);
    wait_ms(kResetMs);
    set_pin(pins::kStmReset, true);
    wait_ms(kStartMs);
}

}  // namespace

void StmLink::configure_for_boot_loader() const {
    // NOLINTNEXTLINE(bugprone-invalid-enum-default-initialization): every one of them is set below
    uart_config_t config{};
    config.baud_rate = kBaudRate;
    config.data_bits = UART_DATA_8_BITS;
    config.parity = UART_PARITY_EVEN;
    config.stop_bits = UART_STOP_BITS_1;
    config.flow_ctrl = UART_HW_FLOWCTRL_DISABLE;
    // The original leaves it at 0, which the driver replaces by its default.
    // NOLINTNEXTLINE(bugprone-invalid-enum-default-initialization): 0 is meant
    config.source_clk = {};
    require(uart_driver_install(kUart, kReceiveBufferBytes, 0, 0, nullptr, 0));
    require(uart_param_config(kUart, &config));
    require(uart_set_pin(kUart, pins::kStmTransmit, pins::kStmReceive, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));
    keep_lines_in_sleep();
    require(uart_set_rts(kUart, 1));
}

void StmLink::enter_boot_loader() {
    constexpr std::uint32_t kSelectMs = 10;
    in_boot_loader_ = true;
    sending_.hold();
    set_pin(pins::kStmReset, false);
    wait_until_sent();
    require(uart_flush_input(kUart));
    wait_until_sent();
    require(uart_driver_delete(kUart));
    configure_for_boot_loader();
    set_pin(pins::kStmBootSelect, true);
    wait_ms(kSelectMs);
    pulse_reset();
    wait_ms(kStartMs);
    set_pin(pins::kStmBootSelect, false);
}

void StmLink::start_program() {
    constexpr std::uint32_t kSelectMs = 50;
    set_pin(pins::kStmBootSelect, false);
    wait_ms(kSelectMs);
    pulse_reset();
    require(uart_driver_delete(kUart));
    configure_uart();
    // The driver's end has reset the threshold to 243 edges, too many to wake the unit. The original forgets this. The
    // other wake-up settings survive and must not be made again (docs/hardware-connections.md, S11 and S2).
    require(uart_set_wakeup_threshold(kUart, kEdgesToWakeUp));
    program_starts_ = program_starts_ + 1;
}

void StmLink::leave_boot_loader() {
    start_program();
    sending_.release();
    in_boot_loader_ = false;
}

bool StmLink::restart_program() {
    const Lock::Use lines = lines_.take_within(0);
    if (!lines) {
        return false;
    }
    const Lock::Use receiver = receiver_.take_within(0);
    if (!receiver) {
        return false;
    }
    sending_.hold();  // no light sleep during the pulse
    start_program();
    sending_.release();
    return true;
}

void StmLink::write_to_boot_loader(std::span<const std::uint8_t> bytes) {
    static_cast<void>(uart_write_bytes(kUart, bytes.data(), bytes.size()));
}

std::span<const std::uint8_t> StmLink::read_from_boot_loader(std::span<std::uint8_t> answer) {
    constexpr std::uint32_t kLongestWaitMs = 5'000;
    constexpr std::uint32_t kPollMs = 10;
    constexpr std::uint32_t kReadWaitMs = 1'000;
    std::size_t waiting = 0;
    for (std::uint32_t waited_ms = 0; waited_ms < kLongestWaitMs; waited_ms += kPollMs) {
        require(uart_get_buffered_data_len(kUart, &waiting));
        if (waiting >= answer.size()) {
            break;
        }
        wait_ms(kPollMs);
    }
    const auto wanted = static_cast<std::uint32_t>(std::min(waiting, answer.size()));
    if (wanted == 0) {
        return {};
    }
    const int count = uart_read_bytes(kUart, answer.data(), wanted, pdMS_TO_TICKS(kReadWaitMs));
    return answer.first(static_cast<std::size_t>(std::max(count, 0)));
}

}  // namespace ot3::board
