#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

#include "ot3/deviations.h"
#include "ot3/settings.h"
#include "ot3/update/fixed_text.h"

/// Weather services as sources of the outside temperature (spec 05b, section 8). The vendor's own service, source 3,
/// does not exist here: there is never a request for it.
namespace ot3::weather {

enum class Service : std::uint8_t { WeatherApi, OpenWeatherMap };

/// Without a scheme and without a path; may stand in the log.
[[nodiscard]] std::string_view host_of(Service service);

/// Why the chosen weather service cannot be asked: "key", "position" or "key and position" if they have not been
/// entered, and other words if they are of no use (B181). Empty if there is a request, and for every other source.
[[nodiscard]] std::string_view what_is_missing(const settings::Settings& settings);

/// Where to ask. It says nothing about the owner but what they have entered: the position and the key.
class Request {
public:
    /// Without the key it is 104 characters at most. Keys have 31 and 32 today and would fit even if each character had
    /// to be encoded.
    static constexpr std::size_t kLongestUrl = 224;

    /// An empty one, which leads nowhere.
    Request() = default;
    /// The request that the settings ask for. Nothing if another source is chosen, if something is missing (B181), or
    /// if the whole does not fit.
    [[nodiscard]] static std::optional<Request> from(const settings::Settings& settings, const Deviations& deviations);

    [[nodiscard]] Service service() const { return service_; }
    /// The complete address, with a zero behind the last character. **Contains key and position: never into a log.**
    [[nodiscard]] const char* secret_url() const { return url_.view().data(); }

    [[nodiscard]] bool operator==(const Request& other) const;
    /// The same service and position, whatever the key.
    [[nodiscard]] bool has_place_of(const Request& other) const;

private:
    // Each returns false if there is no room.
    [[nodiscard]] bool read(const settings::Settings& settings);
    [[nodiscard]] bool add_weather_api(std::string_view key);
    [[nodiscard]] bool add_open_weather_map(std::string_view key);
    [[nodiscard]] bool add_start(std::string_view path);
    [[nodiscard]] bool add_coordinate(std::string_view name, float degrees);
    [[nodiscard]] bool add_key(std::string_view key);
    [[nodiscard]] bool append(std::string_view text);

    Service service_ = Service::WeatherApi;
    float latitude_ = 0.0F;
    float longitude_ = 0.0F;
    update::FixedText<kLongestUrl> url_;
};

}  // namespace ot3::weather
