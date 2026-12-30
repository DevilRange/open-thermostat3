#pragma once

#include "ot3/update_device/updater.h"

namespace ot3::test {

/// Connects the emulator's Ethernet card. Does not wait for an address.
void connect_network();

/// Answers one connection after the other on port 80, for ever. The first line says what is wanted:
/// "GET ..." progress and state as text, "PUT bytes" a file follows, "BACK" to the previous version,
/// "RESTART" a wanted restart.
[[noreturn]] void serve(update::Updater& updater);

/// Somebody has asked for a restart.
[[nodiscard]] bool is_restart_wanted();

}  // namespace ot3::test
