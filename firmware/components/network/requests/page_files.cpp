#include "page_files.h"

#include <algorithm>
#include <array>

#include "cut.h"

namespace ot3::network {

namespace {

constexpr std::string_view kVersionFolder = "/a/";

struct Page {
    std::string_view path;
    std::string_view name;
};
constexpr auto kPages = std::to_array<Page>({
    {"/", "index.html"},
    {"/heating", "heating.html"},
    {"/config", "heating.html"},  // of older versions; bookmarks still work
    {"/dhw", "dhw.html"},
    {"/fwupdate", "fwupdate.html"},
    {"/schedule", "schedule.html"},
    {"/sensor", "sensor.html"},
    {"/connect", "connect.html"},
    {"/system", "system.html"},
    {"/algo", "algo.html"},
    {"/login", "login.html"},
});

const PageFile* file_named(std::span<const PageFile> files, std::string_view name) {
    const auto found = std::ranges::find(files, name, &PageFile::name);
    return found == files.end() ? nullptr : &*found;
}

}  // namespace

FoundFile find_file(std::span<const PageFile> files, const PageRequest& request) {
    if (request.in_setup_mode && request.path == "/") {
        return {.file = file_named(files, "setup.html")};
    }
    if (const auto* const page = std::ranges::find(kPages, request.path, &Page::path); page != kPages.end()) {
        return {.file = file_named(files, page->name)};
    }
    if (!request.path.starts_with(kVersionFolder)) {
        return {.file = file_named(files, rest_after(request.path, 1))};
    }
    // Never the present file below another version, or a browser would keep it there and mix it in after a rollback.
    const std::string_view below = rest_after(request.path, kVersionFolder.size());
    const std::string_view name = rest_after(below, request.version.size());
    if (!below.starts_with(request.version) || !name.starts_with('/')) {
        return {};
    }
    return {.file = file_named(files, rest_after(name, 1)), .never_changes = true};
}

bool is_free_page(std::string_view path) {
    return path == "/login" || path == "/favicon.ico" || path.starts_with(kVersionFolder);
}

}  // namespace ot3::network
