#pragma once

#include <cstddef>
#include <string_view>

#include "ot3/update/firmware_file.h"
#include "ot3/update/fixed_text.h"

namespace ot3::update {

/// How the thermostat answers a file that it does not take (F08, section 3).
struct FileRefusal {
    static constexpr std::size_t kTextBytes = 160;

    std::string_view code;
    int http_status = 0;
    FixedText<kTextBytes> text{};  ///< for a person, with "Nothing was changed." at the end
};

/// For any fault but None. slot_bytes: the limit that FileFault::Size names.
[[nodiscard]] FileRefusal refusal_of(const FileReport& report, std::size_t slot_bytes);

/// The same for a file in the field of the STM32 (F08, section 2.3).
[[nodiscard]] FileRefusal refusal_of(ChipFileFault fault);

}  // namespace ot3::update
