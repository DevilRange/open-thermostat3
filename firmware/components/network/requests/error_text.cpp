#include "error_text.h"

#include "ot3/boiler_faults.h"

namespace ot3::network {

namespace {

/// The health is that of the chosen sensor. The built-in one stands in for it only while it has a good value (F01).
bool is_room_known(const RoomSensorReadings& sensor) {
    using Health = RoomSensorReadings::Health;
    return sensor.health == Health::Good || sensor.health == Health::Warning || sensor.fallback.active;
}

}  // namespace

TroubleLine error_text(const Readings& readings) {
    const link::BoilerModel& boiler = readings.boiler.model;
    const TroubleSigns signs = {
        .boiler_lost = readings.boiler.is_lost,
        .boiler_fault = boiler.fault,
        .boiler_service = boiler.diagnostic,
        .room_is_known = is_room_known(readings.room_sensor),
        .mqtt_in_use = readings.mqtt.in_use,
        .mqtt_connected = readings.mqtt.connected,
    };
    const BoilerFaults faults(boiler.fault_flags);
    return {first_trouble(signs, kNoOwnTrouble),
            {.fault_code = boiler.oem_fault, .faults = faults.text(), .mqtt_error = readings.mqtt.error}};
}

}  // namespace ot3::network
