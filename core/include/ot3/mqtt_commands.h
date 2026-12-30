#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

#include "ot3/hold.h"
#include "ot3/mqtt_deviations.h"
#include "ot3/mqtt_topics.h"
#include "ot3/ot_boiler.h"
#include "ot3/required.h"
#include "ot3/schedule_deviations.h"
#include "ot3/settings.h"
#include "ot3/settings_config.h"
#include "ot3/settings_deviations.h"
#include "ot3/settings_refusal.h"

/// What a message from the broker does (spec 03d, 4.6).
namespace ot3::mqtt {

/// Longer messages are dropped (4.1).
inline constexpr std::size_t kLongestIncoming = 16384;

/// What the caller has to do. Every setting but the room setpoint is already stored.
struct Order {
    enum class Kind : std::uint8_t {
        None,                ///< a setting was changed, or the message was ignored
        RoomTemperature,     ///< give `temperature_c` to control::SettingsPass::pushed_room, with Received::retained
        OutsideTemperature,  ///< the same with pushed_outside
        RoomSetpoint,        ///< give `temperature_c` to schedule::RoomSchedule::set_setpoint (B159)
        IntegralMessage,     ///< give the text to control::IntegralStore::take_message
        Config,              ///< see `config` and `log_stream`
        DisplayOn,
        DisplayDim,
        DisplayOff,
        Hold,         ///< give `hold` to schedule::RoomSchedule::request
        EndBoost,     ///< the same, but only if the hold that runs at this moment is a boost
        KeptCommand,  ///< a command that the broker had kept was ignored (B183, F09): one line in the log
    };
    Kind kind = Kind::None;
    float temperature_c = 0.0F;
    settings::ConfigOutcome config;  ///< points into the payload; one line in the log for its `not_taken`
    std::optional<bool> log_stream;  ///< `otLogStream`: the OpenTherm log for the vendor's cloud, not a setting
    schedule::HoldRequest hold;
    /// Why a `config`, `schedule` or `hold` was ignored; nothing has changed then. For one line in the log. The
    /// original only refuses a schedule that is broken JSON.
    settings::Refusal refusal = settings::Refusal::None;
    /// The payload of a temperature, setpoint or modulation is no number, or none that is allowed; nothing has changed
    /// then. For one line in the log.
    bool number_ignored = false;
};

/// The thermostat that gets the messages. Only the behaviour of the original needs the two older values of
/// `mqttIdTopics` (B141); the caller keeps them.
struct Recipient {
    DeviceId id;
    bool had_id_at_start = true;  ///< when the thermostat was started
    /// Of the start, until a pass in which the schedule runs finds another value than such a pass before. So a schedule
    /// that runs for the first time after the change leaves this as it is.
    bool schedule_had_id = true;
    /// The hold that runs now, after every earlier order has been carried out: ask for it anew for each message, not
    /// once for several. With an older value a command to start the hold that it names is dropped, but never one to end
    /// it.
    Required<schedule::HoldMode> hold;
};

/// A message from the broker.
struct Received {
    std::string_view topic;
    std::string_view payload;
    /// The broker had kept it since before the subscription and hands it out at every connection, so nobody knows how
    /// old it is. Such a command is ignored (B183, F09).
    Required<bool> retained;
};

/// The fixes of everything that a message can change.
struct CommandFixes {
    MqttDeviations mqtt;
    settings::SettingsDeviations settings;
    schedule::ScheduleDeviations schedule;
};

/// Carries out a message. What does not fit is ignored without an answer. `boiler`: its limits belong to the range of
/// the manual setpoint (B60).
[[nodiscard]] Order take_message(settings::Settings& settings, const Recipient& recipient, const Received& message,
                                 const link::BoilerModel& boiler, const CommandFixes& fixes);

}  // namespace ot3::mqtt
