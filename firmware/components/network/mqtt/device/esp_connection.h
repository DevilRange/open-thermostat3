#pragma once

#include <mqtt_client.h>

#include <atomic>
#include <cstdint>
#include <memory>
#include <string_view>
#include <type_traits>

#include "commands.h"
#include "connection.h"
#include "ot3/board/pinned.h"

namespace ot3::network {

/// The connection on esp-mqtt. The library has a task of its own, which receives, and calls handle_event() there; what
/// is sent goes out in the task of the caller. The library connects only when it is told to, because
/// mqtt::Reconnection knows the pauses.
///
/// While the library works for `ha-mqtt`, the task is not watched: a write may last as long as the time limit that the
/// user has set, up to a minute, and the watchdog restarts the unit after 30 s. A slow broker must not do that.
class EspConnection final : public Connection, private board::Pinned {
public:
    /// `commands` has to outlive this.
    explicit EspConnection(Commands& commands) : commands_(commands) {}

    [[nodiscard]] bool begin(const Access& access) override;
    void again() override;
    void end() override;
    [[nodiscard]] LinkReport report() const override { return report_; }
    [[nodiscard]] Hearing hearing() const override;

    [[nodiscard]] bool publish(const mqtt::Message& message) override;
    void subscribe(std::string_view filter) override;
    void report_too_long(std::string_view topic) override;

    /// At the end of each pass of `ha-mqtt`: it is watched again.
    void return_to_watch();

private:
    struct Destroy {
        void operator()(esp_mqtt_client_handle_t client) const { static_cast<void>(esp_mqtt_client_destroy(client)); }
    };
    using Client = std::unique_ptr<std::remove_pointer_t<esp_mqtt_client_handle_t>, Destroy>;

    static void handle_event(void* self, esp_event_base_t base, std::int32_t id, void* data);
    void start_to_hear();
    void note_answer(const esp_mqtt_error_codes_t& error);
    void note_fault(const esp_mqtt_error_codes_t& error);
    void leave_watch();

    Commands& commands_;
    Client client_;
    std::atomic<LinkReport> report_ = LinkReport();
    LinkReport next_failure_;  // only touched by events, which the library sends one after the other
    // Subscriptions of this connection. The first two are written by `ha-mqtt` while it is up, the others by events.
    std::atomic<std::uint8_t> requests_ = 0;
    std::atomic<bool> request_failed_ = false;
    std::atomic<std::uint8_t> answers_ = 0;
    std::atomic<bool> is_refused_ = false;
    bool is_off_watch_ = false;
};

}  // namespace ot3::network
