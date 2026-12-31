#pragma once

#include <nvs.h>

#include <cstddef>
#include <optional>
#include <span>
#include <string_view>

#include "ot3/board/pinned.h"
#include "ot3/storage.h"

namespace ot3::app {

/// A namespace of the flash storage: of the original in the partition `nvs` (specs/03a, 4.1), our own ones in `nvs1`
/// (F11, B.2). Belongs to the task that opened it.
class NvsStorage final : public Storage, private board::Pinned {
public:
    static constexpr std::size_t kTextBufferBytes = kLongestText + 1;
    /// `text_buffer`: kTextBufferBytes to add the zero that NVS wants at the end of a text.
    explicit NvsStorage(std::span<char> text_buffer) : text_buffer_(text_buffer) {}

    /// After the partition was initialised. `name` has at most 15 characters. Without it, or if it fails, there is
    /// nothing to read, and write() returns false. `partition` has to last as long as this object.
    [[nodiscard]] bool open(const char* name, const char* partition = NVS_DEFAULT_PART_NAME);

    /// A text needs room for one more character in `target`, for its zero.
    [[nodiscard]] std::optional<std::size_t> read(std::string_view key, StoredType type,
                                                  std::span<std::byte> target) override;
    [[nodiscard]] bool write(std::string_view key, StoredType type, std::span<const std::byte> content) override;
    void erase(std::string_view key) override;
    [[nodiscard]] Presence look_for(std::string_view key) override;
    /// False: something is still there.
    bool erase_all();

private:
    [[nodiscard]] esp_err_t set(const char* key, StoredType type, std::span<const std::byte> content);
    [[nodiscard]] esp_err_t set_text(const char* key, std::span<const std::byte> content);

    bool is_open_ = false;
    nvs_handle_t handle_ = 0;
    const char* partition_ = NVS_DEFAULT_PART_NAME;
    std::span<char> text_buffer_;
};

}  // namespace ot3::app
