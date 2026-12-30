#include "esp_connection.h"

#include <esp_crt_bundle.h>
#include <esp_task_wdt.h>

#include <array>
#include <cstddef>
#include <string_view>

#include "note.h"

namespace ot3::network {

namespace {

constexpr int kAtMostOnce = 0;  // the quality of service of everything

MessagePart part_of(const esp_mqtt_event_t& event) {
    const auto size_of = [](int length) { return static_cast<std::size_t>(length); };
    return {
        .topic = {event.topic, event.topic == nullptr ? 0 : size_of(event.topic_len)},
        .payload = {event.data, event.data == nullptr ? 0 : size_of(event.data_len)},
        .offset = size_of(event.current_data_offset),
        .total = size_of(event.total_data_len),
        .retained = Retained(event.retain),
    };
}

}  // namespace

bool EspConnection::begin(const Access& access) {
    constexpr int kBufferBytes = 2048;  // as the original, spec 03d, 4.1
    // While the connection is down, the library looks every half of this time whether it was told to end.
    constexpr int kLookMs = 4000;
    // Below the boiler's task (3): the library's own 5 would be above it, during every handshake with TLS.
    constexpr int kPriority = 2;
    leave_watch();
    esp_mqtt_client_config_t config{};
    config.broker.address.uri = access.address;
    config.broker.verification.crt_bundle_attach = esp_crt_bundle_attach;
    config.credentials.client_id = access.client_id;
    config.credentials.username = access.user;
    config.credentials.authentication.password = access.password;
    config.session.keepalive = mqtt::kKeepAliveS;
    config.session.last_will.topic = access.will_topic;
    config.session.last_will.msg = access.will.data();
    config.session.last_will.msg_len = static_cast<int>(access.will.size());
    config.session.last_will.retain = 1;
    config.network.timeout_ms = static_cast<int>(access.timeout_ms);
    config.network.reconnect_timeout_ms = kLookMs;
    config.network.disable_auto_reconnect = true;
    config.buffer.size = kBufferBytes;
    config.task.priority = kPriority;
    client_.reset(esp_mqtt_client_init(&config));
    next_failure_ = {};
    report_ = LinkReport{.step = LinkReport::Step::Trying};
    if (client_ != nullptr &&
        esp_mqtt_client_register_event(client_.get(), MQTT_EVENT_ANY, handle_event, this) == ESP_OK &&
        esp_mqtt_client_start(client_.get()) == ESP_OK) {
        return true;
    }
    client_.reset();
    report_ = LinkReport{
        .step = LinkReport::Step::Down,
        .has_failed = true,
        .fault = mqtt::ConnectionFault::Other,
    };
    return false;
}

void EspConnection::again() {
    LinkReport report = report_;
    report.step = LinkReport::Step::Trying;  // the reason of the last failure stays until it is up
    report_ = report;
    static_cast<void>(esp_mqtt_client_reconnect(client_.get()));  // cannot fail while the connection is down
}

void EspConnection::end() {
    leave_watch();
    client_.reset();
    report_ = LinkReport();
}

bool EspConnection::publish(const mqtt::Message& message) {
    std::array<char, mqtt::Topic::kLongest + 1> topic{};
    if (report().step != LinkReport::Step::Up || message.topic.size() >= topic.size()) {
        return false;
    }
    message.topic.copy(topic.data(), message.topic.size());
    leave_watch();
    // An empty message has to be a null pointer: with a length of 0 the library looks for a zero byte.
    const char* const payload = message.payload.empty() ? nullptr : message.payload.data();
    return esp_mqtt_client_publish(client_.get(), topic.data(), payload, static_cast<int>(message.payload.size()),
                                   kAtMostOnce, message.retained ? 1 : 0) >= 0;
}

Hearing EspConnection::hearing() const {
    if (request_failed_) {
        return Hearing::Failed;
    }
    if (answers_ < requests_) {
        return Hearing::Waiting;
    }
    return is_refused_ ? Hearing::Refused : Hearing::Yes;
}

void EspConnection::subscribe(std::string_view filter) {
    std::array<char, mqtt::Topic::kLongest + 1> topic{};
    filter.copy(topic.data(), mqtt::Topic::kLongest);
    leave_watch();
    requests_ = static_cast<std::uint8_t>(requests_ + 1);  // before the answer can come
    if (esp_mqtt_client_subscribe_single(client_.get(), topic.data(), kAtMostOnce) < 0) {
        request_failed_ = true;
        note_mqtt_topic("could not subscribe: ", filter);
    }
}

void EspConnection::report_too_long(std::string_view topic) {
    note_mqtt_topic("message is too long and is not sent: ", topic);
}

void EspConnection::leave_watch() {
    if (!is_off_watch_) {
        is_off_watch_ = esp_task_wdt_delete(nullptr) == ESP_OK;
    }
}

void EspConnection::return_to_watch() {
    if (is_off_watch_) {
        is_off_watch_ = esp_task_wdt_add(nullptr) != ESP_OK;
    }
}

/// Mostly in the task of the library. A write that fails tells it in the task `ha-mqtt`, never at the same time.
void EspConnection::handle_event(void* self, esp_event_base_t /*base*/, std::int32_t id, void* data) {
    auto& connection = *static_cast<EspConnection*>(self);
    const auto& event = *static_cast<const esp_mqtt_event_t*>(data);
    switch (id) {
        case MQTT_EVENT_CONNECTED:
            connection.start_to_hear();
            connection.report_ = LinkReport{.step = LinkReport::Step::Up};
            break;
        case MQTT_EVENT_SUBSCRIBED:
            connection.note_answer(*event.error_handle);
            break;
        case MQTT_EVENT_DISCONNECTED:
            connection.next_failure_.step = LinkReport::Step::Down;
            connection.next_failure_.has_failed = true;
            connection.report_ = connection.next_failure_;
            connection.next_failure_ = {};
            break;
        case MQTT_EVENT_ERROR:
            connection.note_fault(*event.error_handle);
            break;
        case MQTT_EVENT_DATA:
            connection.commands_.take(part_of(event));
            break;
        default:
            break;
    }
}

/// Nothing is asked for before the connection is up, so here the other task does not write.
void EspConnection::start_to_hear() {
    requests_ = 0;
    request_failed_ = false;
    answers_ = 0;
    is_refused_ = false;
}

/// The broker's answer to a subscription. A refusal comes here too, and not as an error.
void EspConnection::note_answer(const esp_mqtt_error_codes_t& error) {
    if (error.error_type == MQTT_ERROR_TYPE_SUBSCRIBE_FAILED) {
        is_refused_ = true;
    }
    answers_ = static_cast<std::uint8_t>(answers_ + 1);
}

/// Why the connection breaks; the event for that follows.
void EspConnection::note_fault(const esp_mqtt_error_codes_t& error) {
    switch (error.error_type) {
        case MQTT_ERROR_TYPE_TCP_TRANSPORT:
            next_failure_.fault = mqtt::ConnectionFault::Transport;
            break;
        case MQTT_ERROR_TYPE_CONNECTION_REFUSED:
            next_failure_.fault = mqtt::ConnectionFault::Refused;
            next_failure_.refusal = static_cast<std::uint8_t>(error.connect_return_code);
            break;
        default:
            next_failure_.fault = mqtt::ConnectionFault::Other;
            break;
    }
}

}  // namespace ot3::network
