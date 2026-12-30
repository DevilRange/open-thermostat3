#include "change_log.h"

#include <esp_log.h>

#include <array>

#include "ot3/network/hybrid_texts.h"
#include "ot3/weather_request.h"

namespace ot3::app {

void ChangeLog::hybrid_state(const hybrid::Result& result) {
    if (result.decision.state == state_) {
        return;
    }
    state_ = result.decision.state;
    std::array<char, network::kLongestHybridText> buffer{};
    const std::string_view text = network::hybrid_state_text(result, buffer);
    ESP_LOGI("hybrid", "%.*s", static_cast<int>(text.size()), text.data());
}

void ChangeLog::missing_weather_entries(const settings::Settings& settings) {
    const std::string_view missing = weather::what_is_missing(settings);
    if (missing == missing_) {
        return;
    }
    missing_ = missing;
    if (!missing.empty()) {
        ESP_LOGW("weather", "the chosen service is not asked, missing: %.*s", static_cast<int>(missing.size()),
                 missing.data());
    }
}

}  // namespace ot3::app
