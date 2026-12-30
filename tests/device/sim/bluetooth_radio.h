#pragma once

#include <host/ble_gap.h>

#include <array>
#include <cstdint>
#include <deque>
#include <functional>
#include <optional>
#include <utility>
#include <vector>

#include "sim/gatt_link.h"
#include "sim/kernel.h"

namespace ot3::sim {

/// A packet in the air. The address in the order in which it is written.
struct Broadcast {
    std::array<std::uint8_t, 6> address{};
    std::int8_t rssi_dbm = 0;
    std::vector<std::uint8_t> data;
};

/// NimBLE with its task and the radio behind it.
class BluetoothRadio {
public:
    explicit BluetoothRadio(Kernel& kernel) : kernel_(kernel) {}

    // For the test
    /// nimble_port_init() fails, as without memory for the controller.
    void break_start() { starts_ = false; }
    /// nimble_port_init() returns after this time, or never.
    void delay_start(std::uint32_t milliseconds) { start_takes_ms_ = milliseconds; }
    void hang_start() { start_takes_ms_.reset(); }
    /// The controller answers no command, or again. While it is silent it hears nothing, and a scan ends.
    void set_answering(bool answers);
    /// The next scans cannot start.
    void refuse_scans(int count) { refused_scans_ = count; }
    /// The radio refuses to end a scan, also when its time is over. It goes on listening. Until the next reset.
    void refuse_ends() { refuses_ends_ = true; }
    /// The controller falls silent with the next reset, until set_answering(true).
    void fall_silent_at_reset() { silent_at_reset_ = true; }
    /// Ends are not reported any more: a scan goes on for ever unless it is cancelled.
    void lose_ends() { reports_end_ = false; }
    /// Sends now: heard if the radio listens at this moment, which it does not for up to one pass between two scans.
    void send(const Broadcast& packet);
    /// A packet that comes between two scans is heard at the start of the next one instead of being lost.
    void lose_no_packets() { loses_packets_ = false; }

    [[nodiscard]] GattLink& link() { return link_; }

    // For the simulated functions
    /// Something that happens in the host's task.
    void post(std::function<void()> event) { events_.push_back(std::move(event)); }
    [[nodiscard]] bool starts() const { return starts_; }
    void wait_for_start();
    void start_host(std::function<void()> body);
    /// The host's task: hands out what has happened, for ever.
    [[noreturn]] void run_host();
    [[nodiscard]] bool is_synced() const { return runs_ && answers_ && !in_reset_; }
    [[nodiscard]] int start_scan(std::int32_t duration_ms, ble_gap_event_fn* receiver, void* argument);
    [[nodiscard]] int cancel_scan();
    /// NimBLE forgets everything and starts the controller again, in the host's task. If the controller is silent, it
    /// goes on trying by itself: nothing more comes from there until set_answering(true).
    void reset(int reason);
    [[nodiscard]] bool is_scanning() const { return scanning_; }

private:
    void end_scan(unsigned number, int reason);
    void tell_in_step() const;

    Kernel& kernel_;
    GattLink link_{kernel_, *this};
    std::deque<std::function<void()>> events_;
    ble_gap_event_fn* receiver_ = nullptr;
    void* argument_ = nullptr;
    unsigned scan_number_ = 0;
    std::vector<Broadcast> missed_;
    int refused_scans_ = 0;
    bool loses_packets_ = true;
    bool starts_ = true;
    std::optional<std::uint32_t> start_takes_ms_ = 0;
    bool runs_ = false;
    bool answers_ = true;
    bool reports_end_ = true;
    bool refuses_ends_ = false;
    bool in_reset_ = false;
    bool silent_at_reset_ = false;
    bool scanning_ = false;
};

}  // namespace ot3::sim
