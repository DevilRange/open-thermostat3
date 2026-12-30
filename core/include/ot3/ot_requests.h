#pragma once

#include <cstdint>
#include <optional>

#include "ot3/ot_boiler.h"
#include "ot3/requests.h"

namespace ot3::link {

/// Everything the control (specs 01 and 04) wants from the boiler at this moment. The link keeps no copy: the caller
/// hands it in at every pass and answers for it also when the room temperature is unknown (D3).
struct ControlRequest {
    float flow_setpoint_c = kIdleFlowC;  ///< within all limits already
    bool room_known = false;             ///< there has been a room temperature, so `room_filtered_c` is one
    float room_filtered_c = 0.0F;
    Requests wishes;
    bool cooling_mode = false;
    std::uint8_t cooling_level_percent = 0;
};

/// What ID 0 may ask for now: nothing that the boiler does not have, and no heating or cooling while it is lost.
[[nodiscard]] Requests grant(const Requests& wishes, const BoilerModel& boiler, bool boiler_lost);

/// High byte of ID 0 (spec 02, 4.6).
[[nodiscard]] std::uint8_t status_byte(const Requests& requests);

/// The values that words can carry.
struct RequestValues {
    std::uint8_t master_status = 0;
    std::uint8_t master_id = 0;
    std::uint8_t cooling_level_percent = 0;
    std::uint8_t max_modulation_percent = 0;
    float flow_setpoint_c = 0.0F;
    float room_target_c = 0.0F;
    float room_filtered_c = 0.0F;
    std::optional<std::uint8_t> dhw_setpoint_c = std::nullopt;     ///< empty: read it
    std::optional<std::uint8_t> max_ch_setpoint_c = std::nullopt;  ///< empty: read it
};

/// What building words leaves behind.
struct RequestHistory {
    std::uint8_t max_modulation_sent = 0;  ///< how many words with ID 14 count as sent since its value changed
    bool max_modulation_is_open = false;   ///< the last one counts as soon as the boiler has heard it (B145)
    std::uint8_t cooling_level_sent = 0;   ///< in percent
};

/// The word for a data ID (spec 02, 4.6). `count_max_modulation` is off when ID 14 is repeated for ever.
[[nodiscard]] std::uint32_t build_word(std::uint8_t id, const RequestValues& values, bool count_max_modulation,
                                       RequestHistory& history);

}  // namespace ot3::link
