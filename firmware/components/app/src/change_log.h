#pragma once

#include <string_view>

#include "ot3/hybrid_result.h"
#include "ot3/settings.h"

namespace ot3::app {

/// Lines for the log that the main loop writes only when something has changed.
class ChangeLog {
public:
    /// Spec 04b, 4.8.
    void hybrid_state(const hybrid::Result& result);
    /// Without the key and the position themselves (decision 71).
    void missing_weather_entries(const settings::Settings& settings);

private:
    hybrid::State state_ = hybrid::State::Idle;
    std::string_view missing_;
};

}  // namespace ot3::app
