#include "ot3/room_temperature.h"

namespace ot3::control {

RoomState next_room_state(const RoomState& previous, const SensorReading& reading) {
    if (reading.ready && reading.good) {
        return {.raw_c = reading.value_c, .valid = true, .ready = true, .failed = false};
    }
    RoomState next = previous;
    if (reading.ready) {
        next.failed = true;
    } else {
        next.ready = false;
    }
    return next;
}

}  // namespace ot3::control
