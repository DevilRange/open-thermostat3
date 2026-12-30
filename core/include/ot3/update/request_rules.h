#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

#include "ot3/required.h"

namespace ot3::update {

/// An answer that is always the same.
struct Refusal {
    std::string_view code;
    int http_status = 0;
    std::string_view text;  ///< for a person
};

inline constexpr Refusal kBusy{"busy", 409, "Another update is running."};
inline constexpr Refusal kNoMemory{
    "memory",
    503,
    "The thermostat has no memory for that at the moment. Nothing was changed.",
};
inline constexpr Refusal kNoPrevious{"none", 404, "There is no previous version."};
inline constexpr Refusal kTimeout{
    "timeout",
    408,
    "The connection is too slow or was interrupted. Go closer to the Wi-Fi router, or use a computer connected by "
    "cable. Nothing was changed.",
};
inline constexpr Refusal kNoRecord{
    "storage",
    500,
    "The thermostat cannot store that an update is running, so it could not watch over the new version. "
    "Nothing was changed.",
};
inline constexpr Refusal kLost{"lost", 400, "The connection was lost. Nothing was changed."};

/// What a request says about itself before its body is read.
struct RequestHead {
    static constexpr std::size_t kAddressBytes = 16;

    std::array<std::uint8_t, kAddressBytes> sender{};  ///< an IPv4 address as ::ffff:a.b.c.d
    std::string_view host;
    std::string_view origin;  ///< empty: not sent
    std::string_view content_type;
    std::optional<std::size_t> length;
    Required<bool> is_in_setup;  ///< the thermostat is reached by its open hotspot
};

enum class RequestKind : std::uint8_t {
    File,      ///< /fw-upload
    ChipFile,  ///< /fw-upload-stm: the original's page sends no type
    Command,   ///< /ota-back and /ota-seen
};

/// The rules that keep other web pages and other networks out (F08, section 8, points 2 to 5). The session was checked
/// before. Returns the answer, or nullptr if the request may go on.
[[nodiscard]] const Refusal* refusal_of(const RequestHead& head, RequestKind kind);

}  // namespace ot3::update
