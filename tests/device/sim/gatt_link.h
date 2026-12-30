#pragma once

#include <host/ble_gap.h>
#include <host/ble_gatt.h>

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

#include "sim/kernel.h"

namespace ot3::sim {

class BluetoothRadio;

/// A thermometer with the maker's firmware.
struct StockThermometer {
    enum class Fault : std::uint8_t {
        None,
        OutOfReach,
        LateConnection,  ///< the connection comes when the attempt is given up
        NotReported,     ///< connected, but the event with the news never comes
        LostBeforeService,
        NoService,
        NoCharacteristic,
        RefusesRead,
        LostDuringRead,
        SilentToRead,
        Silent,        ///< from the connection on
        NeverCloses,   ///< the end of the connection never comes
        ClosesLate,    ///< it comes after 40 s
        NeverConnects  ///< the attempt never ends, also when it is given up
    };

    std::array<std::uint8_t, 6> address{};
    std::vector<std::uint8_t> value;
    std::int8_t rssi_dbm = -70;
    Fault fault = Fault::None;
};

/// The connection that NimBLE makes to it. Every answer takes 50 ms. Refusals as in ble_gap.c of ESP-IDF 5.5.7
/// (ble_gap_connect_internal, ble_gap_disc_ext_validate); there is memory for one connection, as in our sdkconfig.
class GattLink {
public:
    GattLink(Kernel& kernel, BluetoothRadio& radio) : kernel_(kernel), radio_(radio) {}

    // For the test
    [[nodiscard]] StockThermometer& thermometer() { return thermometer_; }
    [[nodiscard]] bool is_open() const { return is_open_; }
    /// The thermometer goes out of reach while it is connected.
    void drop() { close_after(0); }
    /// From now on there is an attempt that never ends.
    void hang_attempt() { is_connecting_ = attempt_hangs_ = true; }

    // For the simulated functions
    [[nodiscard]] bool is_connecting() const { return is_connecting_; }
    [[nodiscard]] int connect(const ble_addr_t& address, std::int32_t duration_ms, ble_gap_event_fn* receiver,
                              void* argument);
    [[nodiscard]] int cancel();
    [[nodiscard]] std::optional<std::uint16_t> find(const ble_addr_t& address) const;
    [[nodiscard]] int terminate(std::uint16_t handle);
    [[nodiscard]] bool is_open(std::uint16_t handle) const { return is_open_ && handle == handle_; }
    /// NimBLE forgets the attempt and the connection, whatever the radio has not reported.
    void reset(int reason);
    /// Calls `answer` with 0 or an error of NimBLE. With the fault `silent` it does so only when the link breaks, with
    /// the fault `lost` the link breaks at once.
    [[nodiscard]] int ask(std::uint16_t handle, StockThermometer::Fault silent, StockThermometer::Fault lost,
                          std::function<void(int status)> answer);

private:
    void finish_attempt(unsigned number, int status);
    void end_connection();
    void close_after(double milliseconds);

    Kernel& kernel_;
    BluetoothRadio& radio_;
    StockThermometer thermometer_;
    ble_gap_event_fn* receiver_ = nullptr;
    void* argument_ = nullptr;
    std::function<void(int status)> waiting_;
    unsigned attempt_ = 0;
    std::uint16_t handle_ = 0;
    bool is_connecting_ = false;
    bool attempt_hangs_ = false;  // until a reset, whatever the thermometer does later
    bool is_open_ = false;
};

}  // namespace ot3::sim
