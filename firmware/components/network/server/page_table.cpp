#include "page_table.h"

#include <algorithm>
#include <array>
#include <cstddef>

namespace ot3::network {

namespace {

struct Row {
    const char* name;
    const char* content_type;
    bool zipped;
    std::size_t place;
    std::size_t length;
};
// Made by pack_pages.py during the build.
constexpr auto kRows = std::to_array<Row>({
#include "page_table.inc"
});
constexpr std::size_t kDataLength = kRows.back().place + kRows.back().length;

extern "C" const std::array<std::uint8_t, kDataLength> kPageData asm("_binary_page_data_bin_start");

constexpr auto kFiles = [] {
    std::array<PageFile, kRows.size()> files{};
    std::ranges::transform(kRows, files.begin(), [](const Row& row) {
        return PageFile{
            .name = row.name,
            .content_type = row.content_type,
            .zipped = row.zipped,
            .content = std::span(kPageData).subspan(row.place, row.length),
        };
    });
    return files;
}();

}  // namespace

std::span<const PageFile> page_files() {
    return kFiles;
}

}  // namespace ot3::network
