#pragma once

#include <string_view>

#include "ot3/settings.h"
#include "ot3/settings_requests.h"

namespace ot3::settings {

/// Takes a long text piece by piece, for example a web answer.
class TextSink {
public:
    TextSink() = default;
    TextSink(const TextSink&) = delete;
    TextSink& operator=(const TextSink&) = delete;
    TextSink(TextSink&&) = delete;
    TextSink& operator=(TextSink&&) = delete;

    /// False if the piece could not be passed on; then nothing more comes.
    [[nodiscard]] virtual bool put(std::string_view piece) = 0;

protected:
    ~TextSink() = default;
};

/// The answer to `/upload-config`: OK, and what the user has to know besides. False if the sink refused a piece.
[[nodiscard]] bool write_answer(const RestoreOutcome& outcome, TextSink& sink);

/// `/download-config`: the backup file of the original (spec 03a, 4.9), one JSON object with all settings under their
/// storage keys in the order of the table. It contains passwords in clear. False if the sink refused a piece.
[[nodiscard]] bool write_backup(const Settings& settings, TextSink& sink);

}  // namespace ot3::settings
