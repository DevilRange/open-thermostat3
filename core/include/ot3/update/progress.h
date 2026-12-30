#pragma once

#include <cstdint>
#include <string_view>

#include "ot3/update/firmware_file.h"
#include "ot3/update/fixed_text.h"

namespace ot3::update {

/// The answer to /ota-progress (F08, section 9).
class Progress {
public:
    static constexpr std::uint32_t kTransferred = 50;  ///< percent: 0 to 50 transfer, then the check
    static constexpr std::uint32_t kMostWriting = 99;
    static constexpr std::uint32_t kFailureShownMs = 600'000;
    static constexpr std::size_t kTextBytes = 64;
    using Text = FixedText<kTextBytes>;

    void begin();
    /// The version in the file, once it is known. A ':' would end the field, so it becomes a '-'.
    void name(std::string_view version);
    /// So much of the current half, as part of `whole`.
    void note_transferred(std::size_t part, std::size_t whole);
    void note_written(std::size_t part, std::size_t whole);
    void finish();
    /// code: of FileRefusal, "timeout", "lost" or "flash".
    void fail(std::string_view code, std::uint32_t now_ms);

    /// Ends the display of an old failure. The reader can have taken its time before another task told it.
    void tick(std::uint32_t now_ms);
    void put_text(Text& text) const;

private:
    enum class Phase : std::uint8_t { Idle, Running, Done, Failed };

    Phase phase_ = Phase::Idle;
    std::uint32_t percent_ = 0;
    std::uint32_t failed_ms_ = 0;
    FixedText<FileFacts::kTextBytes> version_;
    std::string_view code_;
};

}  // namespace ot3::update
