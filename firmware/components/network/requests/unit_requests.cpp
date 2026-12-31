#include <algorithm>

#include "ot3/settings_backup.h"
#include "ot3/settings_requests.h"
#include "own_settings.h"
#include "routes.h"

namespace ot3::network {

namespace {

/// Collects a text in memory of the caller.
class BufferSink final : public settings::TextSink {
public:
    explicit BufferSink(std::span<char> buffer) : buffer_(buffer) {}

    [[nodiscard]] bool put(std::string_view piece) override {
        if (piece.size() > buffer_.size() - length_) {
            return false;
        }
        std::ranges::copy(piece, buffer_.subspan(length_).begin());
        length_ += piece.size();
        return true;
    }
    [[nodiscard]] std::string_view text() const { return {buffer_.data(), length_}; }

private:
    std::span<char> buffer_;
    std::size_t length_ = 0;
};

}  // namespace

Answer restart(const Job& job) {
    constexpr std::uint32_t kRestartAfterMs = 700;
    job.main->restart(kRestartAfterMs);
    return {.text = "Restarting"};
}

Answer reset_wifi(const Job& job) {
    job.main->reset(Reset::Wifi);
    return {.text = "Restarting into setup mode"};
}

Answer reset_settings(const Job& job) {
    if (job.readings->storage_works) {
        settings::reset_as_new(job.main->settings(), job.readings->own_settings.can_be_stored);
    } else {
        job.main->reset(Reset::Settings);  // erases the storage and restarts (B144)
    }
    return {};
}

Answer download_backup(const Job& job) {
    BufferSink sink(job.buffer);
    if (!settings::write_backup(job.main->settings(), sink)) {
        return {.status = kServerError, .text = kAnswerTooLong};
    }
    return {.type = ContentType::Json, .text = sink.text()};
}

Answer restore_backup(const Job& job) {
    const OwnSettingsBefore before(job.main->settings());
    settings::RestoreOutcome outcome =
        settings::restore_backup(job.main->settings(), job.request->body, job.fixes->settings);
    if (outcome.refusal != settings::Refusal::None) {
        return answer_to(job, outcome.refusal);
    }
    if (!job.readings->own_settings.can_be_stored) {
        outcome.skipped |= before.put_back(job.main->settings());
    }
    BufferSink sink(job.buffer);
    if (!settings::write_answer(outcome, sink)) {
        return {.status = kServerError, .text = kAnswerTooLong};
    }
    return {.text = sink.text()};
}

Answer answer_to(StmUpdate result) {
    switch (result) {
        case StmUpdate::Installed:
            return {.text = "File uploaded successfully"};
        case StmUpdate::Busy:
            return {.status = kConflict, .text = "Another update is running."};
        case StmUpdate::WrongSize:
            return {.status = kBadRequest, .text = "The file must have 1 to 65536 bytes"};
        case StmUpdate::Failed:
            break;
    }
    return {.status = kServerError, .text = "The co-processor could not be written. Upload the file again."};
}

/// Only for a server without the update from a file, as in the tests: in the unit app/update_part.cpp answers first.
Answer update_progress(const Job& /*job*/) {
    return {.text = "idle:"};
}

}  // namespace ot3::network
