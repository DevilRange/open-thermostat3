#include "web_exchange.h"

#include <arpa/inet.h>
#include <doctest/doctest.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <memory>
#include <string>
#include <string_view>

#include "nothing_known.h"
#include "routes.h"
#include "web_bench.h"
#include "web_library_double.h"

/// The body of a request on its way into the memory of the server, with a connection that the test plays.
namespace {

using ot3::network::kLongestBody;
using ot3::network::Method;
using ot3::network::Request;
using ot3::network::WebExchange;
using ot3::network::WebMemory;
using Body = WebExchange::Body;

auto& connection = ot3::test::web_library();  // NOLINT(cppcoreguidelines-avoid-non-const-global-variables): a name

/// Reads a body of `length` bytes of which only `sent` arrive.
struct Upload {
    Upload(std::string_view sent, std::size_t length) {
        connection = {.sent = std::string(sent)};
        raw.method = HTTP_POST;
        raw.content_len = length;
    }
    std::unique_ptr<WebMemory> memory = std::make_unique<WebMemory>();  // so that the sanitizer sees its end
    httpd_req_t raw{};
};

TEST_CASE("a body is read in pieces, up to the size of the memory") {
    const std::string longest(kLongestBody, 'x');
    Upload upload(longest, longest.size());
    WebExchange exchange(&upload.raw, *upload.memory);
    CHECK(exchange.receive_body() == Body::Complete);
    CHECK(exchange.request().body == longest);
}

TEST_CASE("a body that is longer than the memory is not read at all") {
    for (const std::size_t length : {kLongestBody + 1, std::size_t{100'000}}) {
        Upload upload(std::string(length, 'x'), length);
        WebExchange exchange(&upload.raw, *upload.memory);
        CHECK(exchange.receive_body() == Body::TooLong);
        CHECK(exchange.request().body.empty());
        CHECK(connection.reads == 0);
        CHECK(std::ranges::all_of(upload.memory->answer, [](char character) { return character == '\0'; }));
    }
}

TEST_CASE("no address lets the server read more than its memory holds, with or without a login") {
    ot3::test::WebBench open;
    ot3::test::WebBench closed;
    closed.protect("secret");
    for (const ot3::network::Route& route : ot3::network::all_routes()) {
        CAPTURE(route.path);
        const Request headers{.method = route.method, .path = route.path, .content_type = "application/json"};
        for (const std::size_t length : {kLongestBody + 1, std::size_t{100'000}, std::size_t{4'294'967'295}}) {
            CHECK_FALSE(open.reads_body(headers, length));
            CHECK_FALSE(closed.reads_body(headers, length));
        }
        const bool expects_body = route.method == Method::Post && route.path != "/logout";
        CHECK(open.reads_body(headers, 2) == expects_body);
    }
}

/// A socket of this computer that has an address, as one that a phone has reached.
struct BoundSocket {
    BoundSocket() : number(socket(AF_INET, SOCK_DGRAM, 0)) { REQUIRE(number >= 0); }
    ~BoundSocket() { static_cast<void>(close(number)); }
    BoundSocket(const BoundSocket&) = delete;
    BoundSocket& operator=(const BoundSocket&) = delete;
    BoundSocket(BoundSocket&&) = delete;
    BoundSocket& operator=(BoundSocket&&) = delete;
    void bind_to(const void* address, socklen_t size) const {
        REQUIRE(bind(number, static_cast<const sockaddr*>(address), size) == 0);
    }
    int number;
};

TEST_CASE("the address at which a request has arrived tells the set-up network from the router") {
    using ot3::network::Ipv4;
    Upload upload("", 0);
    const WebExchange exchange(&upload.raw, *upload.memory);
    CHECK(exchange.local_address() == Ipv4{});  // no socket

    const BoundSocket plain;
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    plain.bind_to(&address, sizeof(address));
    connection.socket = plain.number;
    CHECK(exchange.local_address() == Ipv4{127, 0, 0, 1});
}

TEST_CASE("what a request says about itself, for the rules of an update") {
    Upload upload("", 700);
    WebExchange exchange(&upload.raw, *upload.memory);
    const ot3::update::RequestHead nothing = exchange.head();
    CHECK(nothing.sender == ot3::test::kNoRequest.sender);  // no connection: refused, as from a foreign network
    CHECK_FALSE(nothing.length.has_value());
    CHECK(nothing.origin.empty());

    connection.headers = {
        {"Host", "thermostat.local"}, {"Origin", "http://thermostat.local"}, {"Content-Length", "700"}};
    const BoundSocket plain;
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(9);
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    const void* const generic = &address;
    REQUIRE(connect(plain.number, static_cast<const sockaddr*>(generic), sizeof(address)) == 0);
    connection.socket = plain.number;
    const ot3::update::RequestHead head = exchange.head();
    CHECK(head.sender == std::array<std::uint8_t, 16>{0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xFF, 127, 0, 0, 1});
    CHECK(head.host == "thermostat.local");
    CHECK(head.origin == "http://thermostat.local");
    CHECK(head.length == 700);
    CHECK(refusal_of(head, ot3::update::RequestKind::ChipFile) == nullptr);
}

TEST_CASE("an address of another part gets the request as it is, with its body unread") {
    Upload upload("file", 4);
    WebExchange exchange(&upload.raw, *upload.memory);
    int calls = 0;
    const ot3::network::ExtraRoute route{
        .is_post = true,
        .path = "/fw-upload",
        .handler =
            [](httpd_req_t* raw, const ot3::update::RequestHead& /*head*/, void* context) {
                ++*static_cast<int*>(context);
                return raw->content_len != 4;
            },
        .context = &calls,
    };
    CHECK_FALSE(exchange.hand_over(route));
    CHECK(calls == 1);
    CHECK(connection.reads == 0);
}

TEST_CASE("a phone's question for the internet is led to the set-up page") {
    Upload upload("", 0);
    WebExchange exchange(&upload.raw, *upload.memory);
    CHECK(exchange.send({.status = 302, .to_setup_page = true}));
    CHECK(connection.location == "http://192.168.4.1/");
}

TEST_CASE("a body that stops") {
    Upload silent("half", 8);
    CHECK(WebExchange(&silent.raw, *silent.memory).receive_body() == Body::Silent);
    Upload lost("half", 8);
    connection.breaks_off = true;
    CHECK(WebExchange(&lost.raw, *lost.memory).receive_body() == Body::Lost);
}

}  // namespace
