#pragma once

#include <span>

#include "page_files.h"

namespace ot3::network {

/// The files of firmware/web in this image.
[[nodiscard]] std::span<const PageFile> page_files();

}  // namespace ot3::network
