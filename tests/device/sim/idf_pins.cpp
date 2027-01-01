// Simulated ESP-IDF functions for pins, UART and I2C. See idf_system.cpp.
#include <driver/gpio.h>
#include <driver/i2c_master.h>
#include <driver/uart.h>

#include <algorithm>
#include <bit>
#include <format>
#include <list>
#include <string>

#include "sim/board.h"

using ot3::sim::Board;
using ot3::sim::Bytes;
using ot3::sim::Field;
using ot3::sim::hex;
using ot3::sim::Kernel;

struct i2c_master_bus_t {
    int unused;
};
struct i2c_master_dev_t {
    std::uint16_t address;
};

namespace {

const char* mode_name(gpio_mode_t mode) {
    switch (mode) {
        case GPIO_MODE_INPUT:
            return "input";
        case GPIO_MODE_OUTPUT:
            return "output";
        case GPIO_MODE_OUTPUT_OD:
            return "output_od";
        case GPIO_MODE_DISABLE:
            break;
    }
    return "disable";
}

const char* interrupt_name(gpio_int_type_t type) {
    switch (type) {
        case GPIO_INTR_NEGEDGE:
            return "negedge";
        case GPIO_INTR_POSEDGE:
            return "posedge";
        case GPIO_INTR_ANYEDGE:
            return "anyedge";
        case GPIO_INTR_LOW_LEVEL:
            return "low_level";
        case GPIO_INTR_HIGH_LEVEL:
            return "high_level";
        case GPIO_INTR_DISABLE:
            break;
    }
    return "disable";
}

/// One transfer on the bus. Without a chip at the address the call fails at once: nothing acknowledges.
/// Waits for the time-out if the bus hangs.
bool i2c_times_out(int timeout_ms) {
    if (!Board::current().i2c_hangs()) {
        return false;
    }
    Kernel::current().sleep_ms(static_cast<std::uint32_t>(timeout_ms));
    return true;
}

esp_err_t transfer(const char* call, i2c_master_dev_handle_t device, std::span<const std::uint8_t> written,
                   std::span<std::uint8_t> answer, int timeout_ms) {
    if (i2c_times_out(timeout_ms)) {
        return ESP_ERR_TIMEOUT;
    }
    ot3::sim::I2cChip* chip = Board::current().chip(device->address);
    std::vector<Field> fields{{"address", device->address}};
    if (!written.empty()) {
        fields.push_back({"tx", hex(written)});
    }
    if (!answer.empty()) {
        fields.push_back({"length", static_cast<long long>(answer.size())});
    }
    fields.push_back({"timeout_ms", timeout_ms});
    if (chip == nullptr) {
        fields.push_back({"result", "no answer"});
    } else {
        const Bytes bytes = chip->transfer(written, answer.size());
        std::ranges::copy(bytes, answer.begin());
        if (!answer.empty()) {
            fields.push_back({"rx", hex(answer)});
        }
    }
    Kernel::current().record(call, fields);
    return chip == nullptr ? ESP_FAIL : ESP_OK;
}

}  // namespace

esp_err_t gpio_config(const gpio_config_t* config) {
    const auto pin = static_cast<gpio_num_t>(std::countr_zero(config->pin_bit_mask));
    Kernel::current().record("gpio_config", {{"gpio", pin},
                                             {"mode", mode_name(config->mode)},
                                             {"pull_up", config->pull_up_en == GPIO_PULLUP_ENABLE ? 1 : 0},
                                             {"pull_down", config->pull_down_en == GPIO_PULLDOWN_ENABLE ? 1 : 0},
                                             {"interrupt", interrupt_name(config->intr_type)}});
    return gpio_set_intr_type(pin, config->intr_type);  // the real one calls it too
}

esp_err_t gpio_set_intr_type(gpio_num_t pin, gpio_int_type_t type) {
    Kernel::current().record("gpio_set_intr_type", {{"gpio", pin}, {"interrupt", interrupt_name(type)}});
    return ESP_OK;
}

esp_err_t gpio_set_level(gpio_num_t pin, std::uint32_t level) {
    Kernel::current().record("gpio_set_level", {{"gpio", pin}, {"level", level}});
    Board::current().set_pin(pin, level != 0);
    return ESP_OK;
}

esp_err_t gpio_set_direction(gpio_num_t pin, gpio_mode_t mode) {
    Kernel::current().record("gpio_set_direction", {{"gpio", pin}, {"mode", mode_name(mode)}});
    return ESP_OK;
}

esp_err_t gpio_set_pull_mode(gpio_num_t pin, gpio_pull_mode_t pull) {
    Kernel::current().record("gpio_set_pull_mode",
                             {{"gpio", pin}, {"pull", pull == GPIO_PULLUP_ONLY ? "up" : "other"}});
    return ESP_OK;
}

esp_err_t gpio_intr_enable(gpio_num_t pin) {
    Kernel::current().record("gpio_intr_enable", {{"gpio", pin}});
    return ESP_OK;
}

esp_err_t gpio_wakeup_enable(gpio_num_t pin, gpio_int_type_t type) {
    Kernel::current().record("gpio_wakeup_enable", {{"gpio", pin}, {"interrupt", interrupt_name(type)}});
    return ESP_OK;
}

esp_err_t gpio_sleep_sel_dis(gpio_num_t pin) {
    Kernel::current().record("gpio_sleep_sel_dis", {{"gpio", pin}});
    return ESP_OK;
}

esp_err_t gpio_install_isr_service(int flags) {
    Kernel::current().record("gpio_install_isr_service", {{"flags", std::format("0x{:x}", flags)}, {"core", 1}});
    return ESP_OK;
}

esp_err_t gpio_isr_handler_add(gpio_num_t pin, gpio_isr_t handler, void* argument) {
    Kernel::current().record("gpio_isr_handler_add", {{"gpio", pin}});
    Board::current().set_edge_handler([handler, argument] { handler(argument); });
    return ESP_OK;
}

esp_err_t uart_param_config(uart_port_t uart, const uart_config_t* config) {
    Kernel::current().record("uart_param_config", {{"uart", uart},
                                                   {"baud_rate", config->baud_rate},
                                                   {"data_bits", 5 + static_cast<int>(config->data_bits)},
                                                   {"parity", config->parity == UART_PARITY_DISABLE ? "none" : "even"},
                                                   {"stop_bits", config->stop_bits == UART_STOP_BITS_1 ? "1" : "other"},
                                                   {"flow_ctrl", config->flow_ctrl},
                                                   {"source_clk", config->source_clk}});
    return ESP_OK;
}

esp_err_t uart_set_pin(uart_port_t uart, int tx, int rx, int rts, int cts) {
    Kernel::current().record("uart_set_pin", {{"uart", uart}, {"tx", tx}, {"rx", rx}, {"rts", rts}, {"cts", cts}});
    Board::current().connect_uart(true);
    return ESP_OK;
}

esp_err_t uart_driver_install(uart_port_t uart, int rx_buffer, int tx_buffer, int queue_size, QueueHandle_t* /*queue*/,
                              int intr_flags) {
    Kernel::current().record("uart_driver_install", {{"uart", uart},
                                                     {"rx_buffer", rx_buffer},
                                                     {"tx_buffer", tx_buffer},
                                                     {"queue", queue_size},
                                                     {"intr_flags", intr_flags}});
    Board::current().set_uart_buffer_bytes(static_cast<std::size_t>(rx_buffer));
    return ESP_OK;
}

esp_err_t uart_set_wakeup_threshold(uart_port_t uart, int edges) {
    Kernel::current().record("uart_set_wakeup_threshold", {{"uart", uart}, {"edges", edges}});
    return ESP_OK;
}

int uart_write_bytes(uart_port_t uart, const void* bytes, std::size_t size) {
    if (Board::current().uart_is_blocked()) {
        return -1;
    }
    const std::span frame(static_cast<const std::uint8_t*>(bytes), size);
    Kernel::current().record("uart_write_bytes", {{"uart", uart}, {"data", hex(frame)}});
    Board::current().stm32_receives(frame);
    return static_cast<int>(size);
}

esp_err_t uart_wait_tx_done(uart_port_t uart, TickType_t wait) {
    Kernel::current().record("uart_wait_tx_done", {{"uart", uart}, {"ticks", wait}});
    return ESP_OK;
}

esp_err_t uart_get_buffered_data_len(uart_port_t /*uart*/, std::size_t* size) {
    *size = Board::current().uart_buffer().size();
    return ESP_OK;
}

esp_err_t uart_flush_input(uart_port_t uart) {
    Kernel::current().record("uart_flush_input", {{"uart", uart}});
    Board::current().uart_buffer().clear();
    return ESP_OK;
}

esp_err_t uart_driver_delete(uart_port_t uart) {
    Kernel::current().record("uart_driver_delete", {{"uart", uart}});
    Board::current().uart_buffer().clear();
    return ESP_OK;
}

esp_err_t uart_set_rts(uart_port_t uart, int level) {
    Kernel::current().record("uart_set_rts", {{"uart", uart}, {"level", level}});
    return ESP_OK;
}

int uart_read_bytes(uart_port_t uart, void* buffer, std::uint32_t size, TickType_t wait) {
    Bytes& waiting = Board::current().uart_buffer();
    const std::size_t count = std::min<std::size_t>(size, waiting.size());
    const std::span taken = std::span(waiting).first(count);
    std::ranges::copy(taken, static_cast<std::uint8_t*>(buffer));
    if (wait == 0) {
        Kernel::current().record("uart_read_bytes", {{"uart", uart}, {"data", hex(taken)}});
    } else {
        Kernel::current().record("uart_read_bytes", {{"uart", uart}, {"timeout_ms", wait}, {"data", hex(taken)}});
    }
    waiting.erase(waiting.begin(), waiting.begin() + static_cast<std::ptrdiff_t>(count));
    return static_cast<int>(count);
}

esp_err_t i2c_new_master_bus(const i2c_master_bus_config_t* config, i2c_master_bus_handle_t* bus) {
    static i2c_master_bus_t the_bus{};
    *bus = &the_bus;
    Kernel::current().record("i2c_new_master_bus", {{"port", config->i2c_port},
                                                    {"sda", config->sda_io_num},
                                                    {"scl", config->scl_io_num},
                                                    {"clk_source", config->clk_source},
                                                    {"glitch_ignore", config->glitch_ignore_cnt},
                                                    {"intr_priority", config->intr_priority},
                                                    {"queue", static_cast<long long>(config->trans_queue_depth)},
                                                    {"pull_up", config->flags.enable_internal_pullup},
                                                    {"critical_section", 0}});
    return ESP_OK;
}

esp_err_t i2c_master_bus_add_device(i2c_master_bus_handle_t /*bus*/, const i2c_device_config_t* config,
                                    i2c_master_dev_handle_t* device) {
    static std::list<i2c_master_dev_t> devices;
    *device = &devices.emplace_back(config->device_address);
    Kernel::current().record("i2c_master_bus_add_device",
                             {{"address", config->device_address},
                              {"address_bits", config->dev_addr_length == I2C_ADDR_BIT_LEN_7 ? 7 : 10},
                              {"scl_hz", config->scl_speed_hz},
                              {"scl_wait_us", config->scl_wait_us},
                              {"flags", config->flags.disable_ack_check}});
    return ESP_OK;
}

esp_err_t i2c_master_bus_reset(i2c_master_bus_handle_t /*bus*/) {
    Kernel::current().record("i2c_master_bus_reset");
    return ESP_OK;
}

esp_err_t i2c_master_probe(i2c_master_bus_handle_t /*bus*/, std::uint16_t address, int timeout_ms) {
    if (i2c_times_out(timeout_ms)) {
        return ESP_ERR_TIMEOUT;
    }
    if (Board::current().chip(address) != nullptr) {
        Kernel::current().record("i2c_master_probe", {{"address", address}, {"timeout_ms", timeout_ms}});
        return ESP_OK;
    }
    Kernel::current().record("i2c_master_probe",
                             {{"address", address}, {"timeout_ms", timeout_ms}, {"result", "no answer"}});
    return ESP_FAIL;
}

esp_err_t i2c_master_transmit(i2c_master_dev_handle_t device, const std::uint8_t* bytes, std::size_t size,
                              int timeout_ms) {
    return transfer("i2c_master_transmit", device, {bytes, size}, {}, timeout_ms);
}

esp_err_t i2c_master_receive(i2c_master_dev_handle_t device, std::uint8_t* answer, std::size_t size, int timeout_ms) {
    return transfer("i2c_master_receive", device, {}, {answer, size}, timeout_ms);
}

esp_err_t i2c_master_transmit_receive(i2c_master_dev_handle_t device, const std::uint8_t* bytes, std::size_t size,
                                      std::uint8_t* answer, std::size_t answer_size, int timeout_ms) {
    return transfer("i2c_master_transmit_receive", device, {bytes, size}, {answer, answer_size}, timeout_ms);
}
