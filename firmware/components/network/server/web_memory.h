#pragma once

#include <array>
#include <cstddef>

#include "chip_upload.h"
#include "live_feed.h"
#include "ot3/update/state_text.h"
#include "web_requests.h"

namespace ot3::network {

/// All headers of a request together are never longer: CONFIG_HTTPD_MAX_REQ_HDR_LEN. So none is ever cut off.
inline constexpr std::size_t kLongestHeader = 2048;
using HeaderText = std::array<char, kLongestHeader + 1>;

/// Everything that one request and its answer need. There is only one request at a time.
struct WebMemory {
    static constexpr std::size_t kLongestAnswer = 24'576;  // the backup with the longest schedule
    static_assert(kLongestAnswer >= update::kStateTextBytes, "WebRequests needs that much for a refusal");

    HeaderText accept{};
    HeaderText authorization{};
    HeaderText content_type{};
    HeaderText cookie{};
    HeaderText host{};
    HeaderText origin{};
    std::array<char, kLongestBody> body{};
    std::array<char, kLongestChipProgram> chip_program{};
    std::array<char, kLongestAnswer> answer{};
    Readings readings;                                  ///< for that answer
    std::array<char, LiveFeed::kLongestState> state{};  ///< for the browsers
    LiveFeed::Memory feed;
};

}  // namespace ot3::network

namespace ot3::reserved {

/// In PSRAM, which starts as zeros: default values that are not 0 are missing there, so whoever reads must write first.
/// Only tasks use it, whose code lies in flash: so none of them runs while the flash is written and the cache is off.
[[nodiscard]] network::WebMemory& web_memory();

}  // namespace ot3::reserved
