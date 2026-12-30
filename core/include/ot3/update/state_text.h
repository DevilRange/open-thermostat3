#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

#include "ot3/required.h"
#include "ot3/update/firmware_file.h"
#include "ot3/update/update_record.h"

namespace ot3::update {

/// What the page may know about the versions on the thermostat.
struct UpdateState {
    FileFacts installed;
    Required<bool> is_previous_known;   ///< somebody has looked since the start
    std::optional<FileFacts> previous;  ///< nothing if the other slot holds no version that could start
    Required<std::size_t> slot_bytes;
    Required<std::uint32_t> trial_seconds_left;  ///< 0: no trial
    std::optional<UpdateRecord> last;            ///< `lost`: only who is missing now
    Required<bool> returns_by_itself;
};

/// Enough for the longest answer.
inline constexpr std::size_t kStateTextBytes = 1024;

/// The answer to /ota-state (F08, section 9), a view of `target`.
[[nodiscard]] std::string_view state_text(std::span<char, kStateTextBytes> target, const UpdateState& state,
                                          bool has_password);

/// {"error":CODE,"text":TEXT}, the answer to a request that is refused.
[[nodiscard]] std::string_view refusal_text(std::span<char, kStateTextBytes> target, std::string_view code,
                                            std::string_view text);

/// {"ok":true,"id":VERSION}, the answer to a file that is good.
[[nodiscard]] std::string_view accepted_text(std::span<char, kStateTextBytes> target, std::string_view version);

}  // namespace ot3::update
