#include "chip_upload.h"

#include <cstdint>

#include "routes.h"

namespace ot3::network {

namespace {

/// In plain text, because the page shows the answer as it is.
Answer text_answer(const update::Refusal& refusal) {
    return {.status = static_cast<std::uint16_t>(refusal.http_status), .text = refusal.text};
}

}  // namespace

ChipUpload::~ChipUpload() {
    if (has_lock_) {
        unit_.update_lock().release(update::LockHolder::Stm32);
    }
}

std::optional<Answer> ChipUpload::begin(const update::RequestHead& head) {
    if (const update::Refusal* const refusal = refusal_of(head, update::RequestKind::ChipFile)) {
        return text_answer(*refusal);
    }
    const std::size_t length = head.length.value_or(0);
    if (length == 0 || length > kLongestChipProgram) {
        return answer_to(StmUpdate::WrongSize);
    }
    has_lock_ = unit_.update_lock().try_take(update::LockHolder::Stm32);
    return has_lock_ ? std::nullopt : std::optional(text_answer(update::kBusy));
}

Answer ChipUpload::install(std::span<const char> file) {
    const void* const bytes = file.data();
    return answer_to(unit_.update_stm32({static_cast<const std::uint8_t*>(bytes), file.size()}));
}

}  // namespace ot3::network
