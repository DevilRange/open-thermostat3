#include "weather_task.h"

#include <esp_attr.h>
#include <esp_http_client.h>
#include <esp_log.h>

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

#include "bounded_line.h"
#include "ot3/board/time.h"

namespace ot3::reserved {

network::WeatherStack& weather_stack() {
    EXT_RAM_BSS_ATTR static network::WeatherStack memory;
    return memory;
}

}  // namespace ot3::reserved

namespace ot3::network {

namespace {

constexpr const char* kTag = "weather";

/// ESP-IDF's client for one request.
class HttpClient {
public:
    explicit HttpClient(const esp_http_client_config_t& config) : handle_(esp_http_client_init(&config)) {}
    HttpClient(const HttpClient&) = delete;
    HttpClient(HttpClient&&) = delete;
    HttpClient& operator=(const HttpClient&) = delete;
    HttpClient& operator=(HttpClient&&) = delete;
    ~HttpClient() {
        if (handle_ != nullptr) {
            static_cast<void>(esp_http_client_cleanup(handle_));
        }
    }
    /// Sends the request and reads the head of the answer.
    [[nodiscard]] bool open() const {
        return handle_ != nullptr && esp_http_client_open(handle_, 0) == ESP_OK &&
               esp_http_client_fetch_headers(handle_) >= 0;
    }
    [[nodiscard]] esp_http_client_handle_t handle() const { return handle_; }

private:
    esp_http_client_handle_t handle_;
};

/// Never the address, which contains the key and the position.
void log(const weather::Transfer& transfer) {
    const std::string_view host = weather::host_of(transfer.request().service());
    const weather::Outcome& outcome = transfer.outcome();
    const std::string_view text = outcome.temperatures ? "ok" : weather::text_of(outcome.failure);
    ESP_LOGI(kTag, "%.*s: %.*s", static_cast<int>(host.size()), host.data(), static_cast<int>(text.size()),
             text.data());
}

}  // namespace

void WeatherTask::send(weather::Transfer& transfer) {
    transfer_ = &transfer;
    is_cancelled_ = false;
    has_ended_ = false;
    if (wish_ == nullptr) {
        start();
    }
    static_cast<void>(xSemaphoreGive(wish_));
}

void WeatherTask::start() {
    constexpr UBaseType_t kPriority = 1;  // as the original
    WeatherStack& stack = reserved::weather_stack();
    const auto body = [](void* self) { static_cast<WeatherTask*>(self)->run(); };
    wish_ = xSemaphoreCreateBinaryStatic(&wish_memory_);
    xTaskCreateStaticPinnedToCore(body, kTag, std::uint32_t{std::tuple_size_v<WeatherStack>}, this, kPriority,
                                  stack.data(), &task_memory_, tskNO_AFFINITY);
}

void WeatherTask::run() {
    while (true) {
        static_cast<void>(xSemaphoreTake(wish_, portMAX_DELAY));
        const std::optional<int> status = ask();
        transfer_->finish(board::now_ms(), status);  // the time after the request, not before it
        log(*transfer_);
        has_ended_ = true;  // from here on the transfer belongs to the main loop
    }
}

std::optional<int> WeatherTask::ask() const {
    constexpr int kBuffer = 512;  // also for the address, which is sent in one piece
    constexpr std::size_t kPiece = 128;
    constexpr std::uint32_t kLargestHead = 4096;
    const BoundedLine line(
        {.longest_ms = weather::Transfer::kLongestMs, .most_bytes = kLargestHead + weather::Transfer::kLargestAnswer},
        is_cancelled_);
    if (line.handle() == nullptr) {
        return std::nullopt;
    }
    esp_http_client_config_t config{};
    config.url = transfer_->request().secret_url();
    config.timeout_ms = weather::Transfer::kLongestCallMs;
    config.disable_auto_redirect = true;
    config.buffer_size = kBuffer;
    config.buffer_size_tx = kBuffer;
    config.transport = line.handle();
    const HttpClient client(config);
    if (!client.open()) {
        return std::nullopt;
    }
    std::array<char, kPiece> piece{};
    int length = 0;
    while ((length = esp_http_client_read(client.handle(), piece.data(), piece.size())) > 0) {
        if (!transfer_->take(board::now_ms(), std::span(piece).first(static_cast<std::size_t>(length)))) {
            return std::nullopt;
        }
    }
    const bool is_complete = length == 0 && esp_http_client_is_complete_data_received(client.handle());
    return is_complete ? std::optional(esp_http_client_get_status_code(client.handle())) : std::nullopt;
}

}  // namespace ot3::network
