#pragma once

namespace ot3::network {

/// pass_web() with a look at the clock: every 5 s one line in the log with the longest pass of the main loop, the free
/// memory and the free stack of the web server. Only in the build for the emulator.
void watched_pass_web();

}  // namespace ot3::network
