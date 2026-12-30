#pragma once

#include <cstdint>
#include <optional>

#include "ot3/deviations.h"
#include "ot3/settings.h"
#include "ot3/settings_pass.h"
#include "ot3/weather_answer.h"
#include "ot3/weather_request.h"

namespace ot3::weather {

/// Decides when a weather service is asked, and gives its answers to the control (spec 05b, section 8). It belongs to
/// the main loop. At most one request runs at a time.
class Client {
public:
    explicit Client(const Deviations& deviations = firmware_deviations()) : deviations_(deviations) {}

    /// To be called in every pass, also without a network. Returns the request to be sent now, or nothing. Each one
    /// that is returned has to end with take(), in whatever way. `now_ms` is the clock read for this call, here and in
    /// take(), never the time of the pass: an end that is later than the next pass would end the pause at once.
    [[nodiscard]] std::optional<Request> next_request(std::uint32_t now_ms, const settings::Settings& settings,
                                                      bool is_online);
    /// The end of the request. Temperatures go to the control, unless source, position or key have changed meanwhile.
    void take(std::uint32_t now_ms, const Outcome& outcome, control::SettingsPass& sensors);

private:
    void want(const std::optional<Request>& request);
    void update(std::uint32_t now_ms);
    [[nodiscard]] std::uint32_t pause_ms() const;
    [[nodiscard]] bool is_overlooked(std::uint32_t now_ms) const;

    Deviations deviations_;
    std::optional<std::uint32_t> seen_revision_;
    std::optional<Request> wanted_;            // what the settings ask for
    std::optional<std::uint32_t> started_ms_;  // the first pass after the start of the device
    std::uint32_t pause_began_ms_ = 0;
    bool is_new_ = false;   // wanted and not asked for yet
    bool is_early_ = true;  // not long since the start
    bool has_weather_api_answered_ = false;
    bool has_open_weather_map_answered_ = false;
    bool is_pausing_ = false;
    bool has_failed_ = false;  // the last request
    bool is_running_ = false;
    bool is_outdated_ = false;  // the running request is not the wanted one any more
};

}  // namespace ot3::weather
