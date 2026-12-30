#pragma once

#include <cstdint>
#include <optional>
#include <string_view>

#include "ot3/weather_request.h"

namespace ot3::weather {

/// Why a request gave no temperature.
enum class Failure : std::uint8_t {
    NotReached,   ///< no connection, or it broke before the answer was complete
    TooSlow,      ///< the time for the whole request is over
    TooLarge,     ///< more than Transfer::kLargestAnswer
    Redirected,   ///< sent to another address, which is not followed (decision 64)
    WrongKey,     ///< unknown, disabled, or without the right to this answer
    QuotaUsedUp,  ///< more requests than the key allows
    Refused,      ///< any other status but 200, for example a position that does not exist
    Unreadable,   ///< status 200, but damaged, or not both temperatures from -50 to 85
};

/// For the log. Never contains anything from the request or the answer.
[[nodiscard]] std::string_view text_of(Failure failure);

struct Temperatures {
    float measured_c = 0.0F;
    float feels_like_c = 0.0F;
};

/// What became of a request: temperatures, or else the reason.
struct Outcome {
    std::optional<Temperatures> temperatures;
    Failure failure = Failure::NotReached;  ///< only meaningful without temperatures
};

/// Reads an answer. `body` can be anything.
[[nodiscard]] Outcome read_answer(Service service, int status, std::string_view body);

}  // namespace ot3::weather
