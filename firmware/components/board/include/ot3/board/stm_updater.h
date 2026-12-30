#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

#include "ot3/board/pinned.h"
#include "ot3/board/stm_link.h"

namespace ot3::board {

/// Writes a new program into the STM32 through the boot loader in its ROM (specs/02, 4.14; specs/05e, section 6; ST's
/// application notes AN2606 and AN3155).
class StmUpdater : private Pinned {
public:
    static constexpr std::size_t kMostBytes = 65'536;

    explicit StmUpdater(StmLink& link) : link_(link) {}

    enum class Result : std::uint8_t {
        Installed,  ///< written and read back correctly
        Failed,     ///< the STM32 may be without a program
        Busy,       ///< its lines are in use; nothing was touched
        WrongSize,  ///< empty or larger than kMostBytes; nothing was touched
    };
    /// Takes 2 to 30 s, or 12 s without an answer of the boot loader; meanwhile no request reaches the boiler and the
    /// display does not wake. The STM32 is started again in any case. Not for the main loop: it would have to report to
    /// the watchdog. There is no check whether the file is a program for the STM32, as in the original.
    [[nodiscard]] Result install(std::span<const std::uint8_t> program);

private:
    StmLink& link_;
};

}  // namespace ot3::board
