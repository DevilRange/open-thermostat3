#include "ot3/bluetooth/thermometer_reader.h"

#include <host/ble_gap.h>
#include <host/ble_gatt.h>
#include <host/ble_hs.h>

#include <algorithm>

#include "nimble_address.h"

namespace ot3::bluetooth {
namespace {

using sensors::ReadStep;
using Message = ThermometerReader::Message;
using Kind = Message::Kind;

constexpr std::int32_t kConnectMs = 12'000;  // spec 05b, 7.5; then NimBLE gives up by itself

// ebe0ccb0-7a0a-4b0c-8a1a-6ff2997da3a6 and ebe0ccc1-..., the last byte first
constexpr ble_uuid128_t kService{
    .u = {.type = BLE_UUID_TYPE_128},
    .value = {0xA6, 0xA3, 0x7D, 0x99, 0xF2, 0x6F, 0x1A, 0x8A, 0x0C, 0x4B, 0x0A, 0x7A, 0xB0, 0xCC, 0xE0, 0xEB},
};
constexpr ble_uuid128_t kCharacteristic{
    .u = {.type = BLE_UUID_TYPE_128},
    .value = {0xA6, 0xA3, 0x7D, 0x99, 0xF2, 0x6F, 0x1A, 0x8A, 0x0C, 0x4B, 0x0A, 0x7A, 0xC1, 0xCC, 0xE0, 0xEB},
};

void tell(void* reader, const Message& message) {
    static_cast<ThermometerReader*>(reader)->tell(message);
}

/// The end of a connection needs no news: NimBLE then ends the step with an error, and refuses the next one.
void take_event(const ble_gap_event& event, void* reader) {
    if (event.type == BLE_GAP_EVENT_CONNECT) {
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-union-access): this type goes with this member
        const auto& connect = event.connect;
        tell(reader, {
                         .kind = connect.status == 0 ? Kind::Connected : Kind::NotConnected,
                         .connection = connect.conn_handle,
                     });
    }
}

/// The connection that NimBLE has to this thermometer.
std::optional<std::uint16_t> connection_to(const sensors::BleAddress& thermometer) {
    const ble_addr_t address = public_address(thermometer);
    ble_gap_conn_desc connection{};
    return ble_gap_conn_find_by_addr(&address, &connection) == 0 ? std::optional(connection.conn_handle) : std::nullopt;
}

Kind kind_of(const ble_gatt_error& error) {
    if (error.status == 0) {
        return Kind::Found;
    }
    return error.status == BLE_HS_EDONE ? Kind::SearchEnded : Kind::Failed;
}

int take_service(std::uint16_t connection, const ble_gatt_error* error, const ble_gatt_svc* service, void* reader) {
    Message message{.kind = kind_of(*error), .connection = connection};
    if (message.kind == Kind::Found) {
        message.first_handle = service->start_handle;
        message.last_handle = service->end_handle;
    }
    tell(reader, message);
    return 0;
}

int take_characteristic(std::uint16_t connection, const ble_gatt_error* error, const ble_gatt_chr* characteristic,
                        void* reader) {
    Message message{.kind = kind_of(*error), .connection = connection};
    if (message.kind == Kind::Found) {
        message.first_handle = characteristic->val_handle;
    }
    tell(reader, message);
    return 0;
}

void take_value(std::uint16_t connection, const ble_gatt_error& error, const ble_gatt_attr* attribute, void* reader) {
    Message message{.connection = connection};
    if (error.status == 0) {
        std::uint16_t size = 0;
        // Its error means that the value was longer; the beginning is there all the same.
        static_cast<void>(ble_hs_mbuf_to_flat(attribute->om, message.value.data(), message.value.size(), &size));
        message.kind = Kind::Value;
        message.size = static_cast<std::uint8_t>(std::min<std::size_t>(size, message.value.size()));
    }
    tell(reader, message);
}

}  // namespace

void ThermometerReader::set_up() {
    queue_ = xQueueCreateStatic(kQueueEntries, sizeof(Message), queue_memory_.data(), &queue_control_);
}

/// If the queue is full the message is lost, and the step runs into its time limit.
void ThermometerReader::tell(const Message& message) {
    static_cast<void>(xQueueSend(queue_, &message, 0));
}

bool ThermometerReader::begin(ReadStep step, const sensors::BleAddress& thermometer) {
    if (step == ReadStep::Connect) {
        close();
        thermometer_ = thermometer;
    }
    first_found_ = 0;
    value_size_ = 0;
    step_ = step;
    const bool has_begun = start(step, thermometer) == 0;
    outcome_ = has_begun ? Outcome::Waiting : Outcome::Failed;
    return has_begun;
}

int ThermometerReader::start(ReadStep step, const sensors::BleAddress& thermometer) {
    const ble_addr_t address = public_address(thermometer);
    if (step == ReadStep::Connect) {
        const auto event = [](ble_gap_event* happened, void* reader) {
            take_event(*happened, reader);
            return 0;
        };
        return ble_gap_connect(BLE_OWN_ADDR_PUBLIC, &address, kConnectMs, nullptr, event, this);
    }
    if (!connection_) {
        return BLE_HS_ENOTCONN;
    }
    switch (step) {
        case ReadStep::FindService:
            return ble_gattc_disc_svc_by_uuid(*connection_, &kService.u, take_service, this);
        case ReadStep::FindCharacteristic:
            return ble_gattc_disc_chrs_by_uuid(*connection_, service_first_, service_last_, &kCharacteristic.u,
                                               take_characteristic, this);
        case ReadStep::ReadValue:
            return ble_gattc_read(
                *connection_, value_handle_,
                [](std::uint16_t connection, const ble_gatt_error* error, ble_gatt_attr* attribute, void* reader) {
                    take_value(connection, *error, attribute, reader);
                    return 0;
                },
                this);
        case ReadStep::None:
        case ReadStep::Connect:
            break;
    }
    return BLE_HS_EINVAL;
}

ThermometerReader::Outcome ThermometerReader::outcome() {
    Message message;
    while (queue_ != nullptr && xQueueReceive(queue_, &message, 0) == pdTRUE) {
        take(message);
    }
    return outcome_;
}

void ThermometerReader::take(const Message& message) {
    if (message.kind == Kind::Connected || message.kind == Kind::NotConnected) {
        take_connection(message);
    } else if (message.connection == connection_) {
        take_result(message);
    }
}

void ThermometerReader::take_connection(const Message& message) {
    const bool is_wanted = outcome_ == Outcome::Waiting && step_ == ReadStep::Connect;
    if (message.kind == Kind::Connected && !is_wanted) {  // it came after the attempt was given up
        static_cast<void>(ble_gap_terminate(message.connection, BLE_ERR_REM_USER_CONN_TERM));
    } else if (message.kind == Kind::Connected) {
        connection_ = message.connection;
        outcome_ = Outcome::Done;
    } else if (is_wanted) {
        outcome_ = Outcome::Failed;
    }
}

void ThermometerReader::take_result(const Message& message) {
    if (message.kind == Kind::Found) {
        first_found_ = message.first_handle;
        last_found_ = message.last_handle;
    } else if (message.kind == Kind::Value) {
        value_ = message.value;
        value_size_ = message.size;
        outcome_ = Outcome::Done;
    } else if (message.kind == Kind::SearchEnded && first_found_ != 0) {
        if (step_ == ReadStep::FindService) {
            service_first_ = first_found_;
            service_last_ = last_found_;
        } else {
            value_handle_ = first_found_;
        }
        outcome_ = Outcome::Done;
    } else {
        outcome_ = Outcome::Failed;
    }
}

std::int8_t ThermometerReader::signal_dbm() const {
    std::int8_t signal_dbm = 0;
    if (connection_) {
        static_cast<void>(ble_gap_conn_rssi(*connection_, &signal_dbm));
    }
    return signal_dbm;
}

void ThermometerReader::close() {
    if (step_ == ReadStep::Connect && outcome_ == Outcome::Waiting && ble_gap_conn_cancel() != 0) {
        connection_ = connection_to(thermometer_);  // made but never reported; NimBLE would refuse the next attempt
    }
    if (connection_) {
        static_cast<void>(ble_gap_terminate(*connection_, BLE_ERR_REM_USER_CONN_TERM));
        connection_.reset();
    }
    step_ = ReadStep::None;
    outcome_ = Outcome::Failed;
}

}  // namespace ot3::bluetooth
