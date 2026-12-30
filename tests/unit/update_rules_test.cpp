// Who may send a file: the rules of F08, section 8, points 2 to 5.
#include <doctest/doctest.h>

#include <algorithm>
#include <string>

#include "ot3/update/request_rules.h"

namespace {

using namespace ot3::update;

using Address = std::array<std::uint8_t, RequestHead::kAddressBytes>;

constexpr Address ipv4(std::uint8_t a, std::uint8_t b, std::uint8_t c, std::uint8_t d) {
    return {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xFF, a, b, c, d};
}

RequestHead good_file() {
    return {.sender = ipv4(192, 168, 7, 9),
            .host = "192.168.7.20",
            .origin = "http://192.168.7.20",
            .content_type = "application/octet-stream",
            .length = 1'500'000,
            .is_in_setup = false};
}

std::string code_of(const RequestHead& head, RequestKind kind = RequestKind::File) {
    const Refusal* const refusal = refusal_of(head, kind);
    if (refusal == nullptr) {
        return "";
    }
    CHECK(refusal->http_status >= 400);
    CHECK_FALSE(refusal->text.empty());
    return std::string(refusal->code);
}

TEST_CASE("rules: a file from the own page, and one sent by a program") {
    RequestHead head = good_file();
    CHECK(code_of(head).empty());
    head.origin = "";
    CHECK(code_of(head).empty());
}

TEST_CASE("rules: the sender is in the own network") {
    const auto sent_from = [](const Address& address) {
        RequestHead head = good_file();
        head.sender = address;
        return code_of(head);
    };
    for (const Address& own : {ipv4(10, 0, 0, 1), ipv4(10, 255, 255, 255), ipv4(172, 16, 0, 1), ipv4(172, 31, 255, 255),
                               ipv4(192, 168, 0, 1), ipv4(169, 254, 3, 4), ipv4(127, 0, 0, 1),
                               Address{0xFE, 0x80, 0, 1}, Address{0xFE, 0xBF}, Address{0xFC}, Address{0xFD, 0x12},
                               Address{0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1}}) {
        CAPTURE(int{own[12]});
        CHECK(sent_from(own).empty());
    }
    for (const Address& other :
         {ipv4(9, 255, 255, 255), ipv4(11, 0, 0, 1), ipv4(172, 15, 0, 1), ipv4(172, 32, 0, 1), ipv4(192, 167, 0, 1),
          ipv4(192, 169, 0, 1), ipv4(198, 51, 100, 7), ipv4(0, 0, 0, 0), Address{0x20, 0x01, 0x0D, 0xB8},
          Address{0xFE, 0xC0}, Address{0xFE, 0x40}, Address{0xFB, 0xFF}, Address{}}) {
        CAPTURE(int{other[12]});
        CHECK(sent_from(other) == "foreign");
    }
}

TEST_CASE("rules: the page was opened by an address that nobody outside can point at the thermostat") {
    const auto opened_as = [](std::string_view host) {
        RequestHead head = good_file();
        head.host = host;
        head.origin = "";
        return code_of(head);
    };
    for (const char* const own : {"192.168.7.20", "192.168.7.20:80", "[fe80::1]", "thermostat", "Thermostat:80",
                                  "ot3.local", "OT3.LOCAL.", "a.b.lan", "x.home", "x.internal", "x.home.arpa"}) {
        CAPTURE(own);
        CHECK(opened_as(own).empty());
    }
    for (const char* const other : {"", ".", ":80", "example.com", "192.168.7.20.example.com", "local.example",
                                    ".local", "thermostat.local.example.org", "xlocal.de", "home.arpa.com"}) {
        CAPTURE(other);
        CHECK(opened_as(other) == "foreign");
    }
}

TEST_CASE("rules: another web page cannot send anything") {
    const auto sent_by = [](std::string_view origin) {
        RequestHead head = good_file();
        head.host = "ot3.local";
        head.origin = origin;
        return code_of(head);
    };
    CHECK(sent_by("http://ot3.local").empty());
    CHECK(sent_by("http://OT3.local").empty());
    for (const char* const other :
         {"null", "http://", "https://ot3.local", "http://ot3.local:8080", "http://example.com", "ot3.local",
          "http://ot3.local.example.com", "http://192.168.7.20"}) {
        CAPTURE(other);
        CHECK(sent_by(other) == "foreign");
    }
}

TEST_CASE("rules: type, set-up and length") {
    const auto sent_as = [](std::string_view type, RequestKind kind) {
        RequestHead head = good_file();
        head.content_type = type;
        return code_of(head, kind);
    };
    for (const RequestKind kind : {RequestKind::File, RequestKind::ChipFile}) {
        CHECK(sent_as("application/octet-stream", kind).empty());
        CHECK(sent_as("Application/Octet-Stream ; x=y", kind).empty());
        CHECK(sent_as("multipart/form-data; boundary=a", kind) == "type");
        CHECK(sent_as("text/plain", kind) == "type");
        CHECK(sent_as("application/json", kind) == "type");
    }
    CHECK(sent_as("", RequestKind::File) == "type");
    CHECK(sent_as("", RequestKind::ChipFile).empty());
    CHECK(sent_as("application/json; charset=utf-8", RequestKind::Command).empty());
    CHECK(sent_as("", RequestKind::Command) == "type");
    CHECK(sent_as("application/octet-stream", RequestKind::Command) == "type");

    RequestHead head = good_file();
    head.length.reset();
    CHECK(code_of(head) == "length");
    CHECK(code_of(head, RequestKind::ChipFile) == "length");
    head.is_in_setup = true;
    CHECK(code_of(head) == "setup");
    head.content_type = "application/json";
    CHECK(code_of(head, RequestKind::Command) == "setup");
    head.is_in_setup = false;
    CHECK(code_of(head, RequestKind::Command).empty());
}

}  // namespace
