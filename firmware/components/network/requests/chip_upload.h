#pragma once

#include <cstddef>
#include <optional>
#include <span>

#include "http.h"
#include "ot3/network/unit.h"
#include "ot3/update/request_rules.h"

namespace ot3::network {

/// As the original; the memory of the STM32.
inline constexpr std::size_t kLongestChipProgram = 65'536;

/// One request to `/fw-upload-stm`: the program of the STM32 as raw file. As long as it lives after begin(), no other
/// update, reset or restore can start (F08, section 4).
class ChipUpload {
public:
    explicit ChipUpload(Unit& unit) : unit_(unit) {}
    ChipUpload(const ChipUpload&) = delete;
    ChipUpload(ChipUpload&&) = delete;
    ChipUpload& operator=(const ChipUpload&) = delete;
    ChipUpload& operator=(ChipUpload&&) = delete;
    ~ChipUpload();

    /// After the sign-in, before the file is read: the answer if it goes no further.
    [[nodiscard]] std::optional<Answer> begin(const update::RequestHead& head);
    /// Only with the complete file. Takes 2 to 12 s, or longer for a large one. Says what has happened (B26).
    [[nodiscard]] Answer install(std::span<const char> file);

private:
    Unit& unit_;
    bool has_lock_ = false;
};

}  // namespace ot3::network
