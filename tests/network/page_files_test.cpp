#include "page_files.h"

#include <doctest/doctest.h>

#include <array>
#include <string>

#include "settings_bench.h"
#include "web_bench.h"

namespace {

using ot3::network::find_file;
using ot3::network::FoundFile;
using ot3::network::PageFile;

constexpr std::array<PageFile, 6> kFiles = {{
    {.name = "index.html"},
    {.name = "heating.html"},
    {.name = "login.html"},
    {.name = "setup.html"},
    {.name = "js/dial.js"},
    {.name = "img/icon.svg"},
}};

std::string name_at(std::string_view path, bool in_setup_mode = false) {
    const FoundFile found = find_file(kFiles, {.path = path, .version = "1.2.0", .in_setup_mode = in_setup_mode});
    return found.file == nullptr ? "404" : std::string(found.file->name);
}

TEST_CASE("pages have short addresses") {
    CHECK(name_at("/") == "index.html");
    CHECK(name_at("/heating") == "heating.html");
    CHECK(name_at("/config") == "heating.html");
    CHECK(name_at("/login") == "login.html");
    CHECK(name_at("/heating/") == "404");
    CHECK(name_at("/system") == "404");  // not in this list of files
    CHECK(name_at("/js/dial.js") == "js/dial.js");
    CHECK(name_at("") == "404");
    CHECK(name_at("//index.html") == "404");
}

TEST_CASE("files below the version, and only below this one") {
    CHECK(name_at("/a/1.2.0/js/dial.js") == "js/dial.js");
    CHECK(find_file(kFiles, {.path = "/a/1.2.0/js/dial.js", .version = "1.2.0"}).never_changes);
    CHECK_FALSE(find_file(kFiles, {.path = "/js/dial.js", .version = "1.2.0"}).never_changes);
    CHECK_FALSE(find_file(kFiles, {.path = "/", .version = "1.2.0"}).never_changes);
    for (const char* const path : {"/a/1.1.9/js/dial.js", "/a/1.2.01/js/dial.js", "/a/1.2.0", "/a/1.2.0/", "/a/",
                                   "/a/VERSION/js/dial.js", "/a/1.2.0js/dial.js", "/a//js/dial.js"}) {
        CAPTURE(path);
        CHECK(name_at(path) == "404");
    }
}

TEST_CASE("the set-up mode has its own first page") {
    CHECK(name_at("/", true) == "setup.html");
    CHECK(name_at("/a/1.2.0/img/icon.svg", true) == "img/icon.svg");
}

TEST_CASE("free without a login: the login page and what belongs to a version") {
    using ot3::network::is_free_page;
    CHECK(is_free_page("/login"));
    CHECK(is_free_page("/a/1.2.0/js/dial.js"));
    CHECK_FALSE(is_free_page("/"));
    CHECK_FALSE(is_free_page("/js/dial.js"));
    CHECK_FALSE(is_free_page("/login/x"));
}

TEST_CASE("a page asks for the login, a script gets 401") {
    ot3::test::WebBench bench;
    CHECK_FALSE(bench.refuse_unsigned({.path = "/"}).has_value());
    bench.protect("secret");
    const auto page = bench.refuse_unsigned({.path = "/", .accept = "text/html,application/xhtml+xml"});
    REQUIRE(page.has_value());
    CHECK(page->status == 302);
    CHECK(page->to_login_page);
    CHECK(bench.refuse_unsigned({.path = "/js/dial.js", .accept = "*/*"})->status == 401);
    CHECK_FALSE(bench.refuse_unsigned({.path = "/login", .accept = "text/html"}).has_value());
    CHECK_FALSE(bench.refuse_unsigned({.path = "/", .cookie = bench.cookie_for("secret")}).has_value());
}

}  // namespace
