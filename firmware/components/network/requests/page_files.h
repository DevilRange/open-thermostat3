#pragma once

#include <cstdint>
#include <span>
#include <string_view>

namespace ot3::network {

/// One file of the web page in the image. pack_pages.py makes the list.
struct PageFile {
    std::string_view name;  ///< `index.html`, `js/dial.js`
    const char* content_type = "";
    bool zipped = false;
    std::span<const std::uint8_t> content;
};

/// The pages by their short addresses, and everything else by its name (spec 03c, 4.2).
struct PageRequest {
    std::string_view path;
    std::string_view version;    ///< of this firmware
    bool in_setup_mode = false;  ///< `/` is the set-up page then
};

struct FoundFile {
    const PageFile* file = nullptr;  ///< nothing: 404
    /// The address names the version, so its content never changes and browsers may keep it without asking.
    bool never_changes = false;
};
[[nodiscard]] FoundFile find_file(std::span<const PageFile> files, const PageRequest& request);

/// True if nobody has to be signed in for this address: the login page and the files that belong to a version. They
/// hold nothing of the household.
[[nodiscard]] bool is_free_page(std::string_view path);

}  // namespace ot3::network
