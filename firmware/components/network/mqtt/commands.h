#pragma once

#include <optional>
#include <span>
#include <string_view>

#include "message_parts.h"
#include "ot3/mqtt_commands.h"
#include "ot3/mqtt_live.h"
#include "ot3/mqtt_topics.h"
#include "ot3/network/unit.h"
#include "password.h"

namespace ot3::network {

/// Carries out what the broker sends (spec 03d, 4.6). Belongs to the task of the library, which waits for the main
/// loop with every message: about 50 ms.
class Commands {
public:
    /// `memory`: for one message, mqtt::kLongestIncoming. `unit` and `crypto` have to outlive this.
    Commands(Unit& unit, Crypto& crypto, const mqtt::DeviceId& id, std::span<char> memory)
        : unit_(&unit), crypto_(&crypto), id_(id), parts_(memory) {}

    void take(const MessagePart& part);

private:
    [[nodiscard]] mqtt::Order take_message(MainLoop& main, const mqtt::Received& message);
    [[nodiscard]] mqtt::Order execute(MainLoop& main, const mqtt::Received& message);
    void carry_out(const mqtt::Received& message);
    void set_password(const settings::ConfigOutcome& config);

    Unit* unit_;
    Crypto* crypto_;
    mqtt::DeviceId id_;
    MessageParts parts_;
    mqtt::CommandFixes fixes_;
    mqtt::LiveValues live_;  // of the last command; here because it is large for a stack
};

}  // namespace ot3::network
