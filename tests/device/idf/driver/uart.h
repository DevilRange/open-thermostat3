#pragma once
#include <cstddef>
#include <cstdint>

#include "../esp_err.h"
#include "../freertos/queue.h"
#define UART_PIN_NO_CHANGE (-1)
enum uart_port_t { UART_NUM_0, UART_NUM_1 };
enum uart_word_length_t { UART_DATA_8_BITS = 3 };
enum uart_parity_t { UART_PARITY_DISABLE = 0, UART_PARITY_EVEN = 2 };
enum uart_stop_bits_t { UART_STOP_BITS_1 = 1 };
enum uart_hw_flowcontrol_t { UART_HW_FLOWCTRL_DISABLE = 0 };
enum uart_sclk_t { UART_SCLK_DEFAULT = 4 };
struct uart_config_t {
    int baud_rate;
    uart_word_length_t data_bits;
    uart_parity_t parity;
    uart_stop_bits_t stop_bits;
    uart_hw_flowcontrol_t flow_ctrl;
    std::uint8_t rx_flow_ctrl_thresh;
    uart_sclk_t source_clk;
};
esp_err_t uart_param_config(uart_port_t uart, const uart_config_t* config);
esp_err_t uart_set_pin(uart_port_t uart, int tx, int rx, int rts, int cts);
esp_err_t uart_driver_install(uart_port_t uart, int rx_buffer, int tx_buffer, int queue_size, QueueHandle_t* queue,
                              int intr_flags);
esp_err_t uart_set_wakeup_threshold(uart_port_t uart, int edges);
int uart_write_bytes(uart_port_t uart, const void* bytes, std::size_t size);
esp_err_t uart_wait_tx_done(uart_port_t uart, TickType_t wait);
esp_err_t uart_get_buffered_data_len(uart_port_t uart, std::size_t* size);
int uart_read_bytes(uart_port_t uart, void* buffer, std::uint32_t size, TickType_t wait);
esp_err_t uart_flush_input(uart_port_t uart);
esp_err_t uart_driver_delete(uart_port_t uart);
esp_err_t uart_set_rts(uart_port_t uart, int level);
