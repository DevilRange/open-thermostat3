#pragma once

#include <functional>

namespace ot3::device_test {

/// Checks `body` in a process of its own and takes over what failed there. For a case that starts the network: its
/// parts are made to live as long as the program, so every simulated unit after it would have one that runs already.
void apart(const std::function<void()>& body);

}  // namespace ot3::device_test
