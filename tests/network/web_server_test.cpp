#include "web_server.h"

#include <arpa/inet.h>
#include <doctest/doctest.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <string>

#include "printed_text.h"
#include "radio_double.h"
#include "web_library_double.h"
#include "web_unit.h"

/// The web server with its routes, on a double of ESP-IDF's library.
namespace {

using ot3::network::ExtraRoute;
using ot3::network::StmUpdate;
using ot3::network::WebServer;
using ot3::test::web_library;
using ot3::update::LockHolder;
using Kind = ot3::network::RadioEvent::Kind;
using Id = ot3::settings::Id;

/// Counts its calls and answers nothing.
bool count_call(httpd_req_t* /*raw*/, const ot3::update::RequestHead& /*head*/, void* context) {
    ++*static_cast<int*>(context);
    return true;
}

/// A connection of this computer with itself: its address at both ends is 127.0.0.1.
class Loopback {
public:
    Loopback() : number_(socket(AF_INET, SOCK_DGRAM, 0)) {
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_port = htons(9);
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        const void* const generic = &address;
        REQUIRE(connect(number_, static_cast<const sockaddr*>(generic), sizeof(address)) == 0);
    }
    ~Loopback() { static_cast<void>(close(number_)); }
    Loopback(const Loopback&) = delete;
    Loopback(Loopback&&) = delete;
    Loopback& operator=(const Loopback&) = delete;
    Loopback& operator=(Loopback&&) = delete;
    [[nodiscard]] int number() const { return number_; }

private:
    int number_;
};

struct ServerBench {
    explicit ServerBench(std::string_view stored = "Home") {
        web_library() = {};
        web_library().socket = loopback.number();
        radio.flash = ot3::test::credentials(stored, "secret-1");
        wifi.start(0);
    }
    void tell(const ot3::network::RadioEvent& event) {
        radio.event = event;
        pass();
    }
    void pass(std::uint32_t after_ms = 50) {
        web_library().now_ms += after_ms;
        wifi.pass(web_library().now_ms);
        server.pass();
    }
    /// Sends a request with its whole body. True: the connection stays open.
    bool send(httpd_method_t method, std::string_view address, const std::string& body = {}) {
        web_library().sent = body;
        return deliver(method, address, body.size());
    }
    /// The same with a body that says to have `length` bytes.
    bool deliver(httpd_method_t method, std::string_view address, std::size_t length) {
        auto& library = web_library();
        library.reads = 0;
        library.status = "200 OK";
        library.text.clear();
        library.headers["Host"] = "192.168.1.30";
        library.headers["Content-Length"] = std::to_string(length);
        httpd_req_t raw{};
        raw.method = method;
        raw.content_len = length;
        address.copy(std::data(raw.uri), sizeof(raw.uri) - 1);
        const auto route = std::ranges::find_if(library.routes, [method](const httpd_uri_t& known) {
            return !known.is_websocket && known.method == method;
        });
        REQUIRE(route != library.routes.end());
        return route->handler(&raw) == ESP_OK;
    }
    void protect() {
        unit.values.set<Id::WebAuthEn>(true);
        REQUIRE(unit.values.set(Id::WebAuthHash, std::string(96, 'a')));
        pass();
    }

    Loopback loopback;
    ot3::test::TestUnit unit{ot3::Deviations{}};
    ot3::test::TestRadio radio;
    ot3::network::WifiPart wifi{radio, ot3::network::names_of({0xA0, 0xB1, 0xC2, 0x0D, 0xEE, 0x7F})};
    int extra_calls = 0;
    std::array<ExtraRoute, 2> extra = {{
        {.is_post = true, .path = "/fw-upload", .handler = count_call, .context = &extra_calls},
        {.is_post = false, .path = "/ota-progress", .handler = count_call, .context = &extra_calls},
    }};
    WebServer server{unit, wifi, "1.0", extra};
};

TEST_CASE("B150: the web server is started once, however often the Wi-Fi is lost") {
    constexpr int kLosses = 100;
    ServerBench bench;
    bench.tell({.kind = Kind::Started});
    const std::size_t routes = web_library().routes.size();
    CHECK(routes == 3);
    for (int loss = 0; loss < kLosses; ++loss) {
        bench.tell({.kind = Kind::Linked});
        bench.tell({.kind = Kind::Addressed, .address = {192, 0, 2, static_cast<std::uint8_t>(loss)}});
        CHECK_FALSE(bench.wifi.address().empty());
        CHECK(bench.send(HTTP_GET, "/config-state"));
        CHECK(web_library().status == "200 OK");
        bench.tell({.kind = Kind::LinkLost, .reason = 200});
        CHECK(bench.wifi.address().empty());
    }
    CHECK(web_library().starts == 1);
    CHECK(web_library().routes.size() == routes);
}

TEST_CASE("a web server that cannot start is tried again after 30 s and does not stop the unit") {
    ServerBench bench;
    web_library().can_start = false;
    bench.pass();
    bench.pass(29'000);
    CHECK(web_library().starts == 1);
    bench.pass(1'000);
    CHECK(web_library().starts == 2);
    web_library().can_start = true;
    bench.pass(30'000);
    bench.pass(30'000);
    CHECK(web_library().starts == 3);
    CHECK(web_library().routes.size() == 3);
}

TEST_CASE("the program of the STM32 goes from the request to the unit, and the page hears the result") {
    ServerBench bench;
    bench.pass();
    const std::string program(65'536, '\x07');
    CHECK(bench.send(HTTP_POST, "/fw-upload-stm", program));
    CHECK(web_library().status == "200 OK");
    CHECK(web_library().text == "File uploaded successfully");
    CHECK(bench.unit.chip_program.size() == program.size());
    CHECK(bench.unit.holder_during_update == LockHolder::Stm32);

    bench.unit.chip_result = StmUpdate::Failed;
    CHECK(bench.send(HTTP_POST, "/fw-upload-stm", "short"));
    CHECK(web_library().status == "500 Internal Server Error");

    bench.unit.chip_program.clear();
    CHECK(bench.send(HTTP_POST, "/fw-upload-stm", program + "x"));
    CHECK(web_library().status == "400 Bad Request");
    CHECK(web_library().reads == 0);
    CHECK(bench.unit.chip_program.empty());
    CHECK(bench.unit.lock.holder() == LockHolder::Nobody);
}

TEST_CASE("a program for the STM32 that does not arrive completely changes nothing") {
    ServerBench bench;
    bench.pass();
    for (const std::size_t arrived : {std::size_t{0}, std::size_t{1}, std::size_t{500}, std::size_t{999}}) {
        CAPTURE(arrived);
        web_library().sent = std::string(arrived, 'x');
        CHECK_FALSE(bench.deliver(HTTP_POST, "/fw-upload-stm", 1000));
        CHECK(web_library().status == "408 Request Timeout");
        CHECK(bench.unit.lock.holder() == LockHolder::Nobody);
    }
    web_library().breaks_off = true;
    CHECK_FALSE(bench.deliver(HTTP_POST, "/fw-upload-stm", 1000));
    CHECK(bench.unit.chip_program.empty());
    CHECK(bench.send(HTTP_POST, "/fw-upload-stm", "all of it"));  // the next request is answered
    CHECK(web_library().status == "200 OK");
}

TEST_CASE("with a password, nobody installs anything without signing in; the file is not even read") {
    ServerBench bench;
    bench.pass();
    bench.protect();
    for (const char* const address : {"/fw-upload-stm", "/fw-upload"}) {
        CHECK(bench.send(HTTP_POST, address, "file"));
        CHECK(web_library().status == "401 Unauthorized");
        CHECK(web_library().reads == 0);
    }
    CHECK(bench.send(HTTP_GET, "/ota-progress"));
    CHECK(web_library().status == "401 Unauthorized");
    CHECK(bench.extra_calls == 0);
    CHECK(bench.unit.chip_program.empty());
}

/// Requests with a secret in the headers, the address and the body: also too long and never complete. True: the last
/// one was refused without waiting for its body.
bool send_secrets(ServerBench& bench) {
    web_library().headers["Authorization"] = "Bearer Xq7bearer";
    web_library().headers["Cookie"] = "otsess=Xq7session";
    for (const char* const address :
         {"/config-state?key=Xq7address", "/download-config", "/Xq7file", "/ota-progress"}) {
        CHECK(bench.send(HTTP_GET, address));
    }
    for (const char* const address :
         {"/save-config", "/upload-config", "/login", "/api/set", "/Xq7none", "/fw-upload"}) {
        CHECK(bench.send(HTTP_POST, address,
                         R"({"mqttPassword":"Xq7broker","mqttPass":"Xq7broker","password":"Xq7login"})"));
    }
    CHECK(bench.deliver(HTTP_POST, "/save-config", 100'000));
    web_library().sent = R"({"mqttPassword":"Xq7cut)";
    return bench.deliver(HTTP_POST, "/save-config", 1000);
}

TEST_CASE("the web server writes nothing of a request: no body, no header, no address and no session") {
    ot3::test::PrintedText log;
    std::string session;
    {
        ServerBench bench;
        web_library().can_start = false;
        bench.pass();
        web_library().can_start = true;
        bench.pass(30'000);
        CHECK_FALSE(send_secrets(bench));
        CHECK(web_library().status == "408 Request Timeout");
        CHECK(bench.unit.values.get<Id::MqttPass>() == "Xq7broker");  // the body has really arrived
        bench.protect();
        CHECK(send_secrets(bench));
        CHECK(web_library().status == "401 Unauthorized");
        bench.unit.values.set<Id::WebAuthEn>(false);
        bench.pass(1000);
        CHECK(bench.send(HTTP_POST, "/save-config", R"({"webAuthEn":true,"webAuthPass":"Xq7page"})"));
        bench.pass(1000);
        CHECK(bench.send(HTTP_POST, "/login", R"({"password":"Xq7page"})"));
        session = web_library().cookie.substr(0, web_library().cookie.find(';'));
        web_library().headers["Cookie"] = session;
        CHECK(bench.send(HTTP_GET, "/config-state"));
        CHECK(web_library().status == "200 OK");
    }
    const std::string text = log.end();
    CAPTURE(text);
    CHECK(text.find("web server: ") != std::string::npos);  // the log is really there
    CHECK(text.find("Xq7") == std::string::npos);
    REQUIRE(session.size() == std::string_view("otsess=").size() + ot3::network::kSessionLength);
    CHECK(text.find(session.substr(session.find('=') + 1)) == std::string::npos);
}

TEST_CASE("the web server writes nothing of what the set-up page sends") {
    ot3::test::PrintedText log;
    {
        ServerBench bench("");
        bench.radio.portal_address = {127, 0, 0, 1};
        web_library().can_start = false;
        bench.pass();
        web_library().can_start = true;
        bench.pass(30'000);
        bench.tell({.kind = Kind::Started});
        CHECK(bench.send(HTTP_POST, "/api/configure", R"({"ssid":"Home","password":"Xq7home"})"));
        CHECK(web_library().text.find("success") != std::string::npos);
        CHECK(bench.radio.tried == "Home");
    }
    const std::string text = log.end();
    CAPTURE(text);
    CHECK(text.find("web server: ") != std::string::npos);  // the log is really there
    CHECK(text.find("Xq7") == std::string::npos);
}

TEST_CASE("addresses of another part come before the server's own, with their method") {
    ServerBench bench;
    bench.pass();
    CHECK(bench.send(HTTP_POST, "/fw-upload?removeExtras=1", "file"));
    CHECK(bench.extra_calls == 1);
    CHECK(web_library().reads == 0);
    CHECK(bench.send(HTTP_GET, "/ota-progress"));
    CHECK(bench.extra_calls == 2);
    CHECK(web_library().text.empty());  // not the "idle:" of the table
    CHECK(bench.send(HTTP_GET, "/fw-upload"));
    CHECK(bench.extra_calls == 2);
    CHECK(web_library().status == "404 Not Found");
}

TEST_CASE("from the open set-up network nothing can be installed") {
    ServerBench bench("");
    bench.radio.portal_address = {127, 0, 0, 1};  // the phone is in the network of the unit
    bench.tell({.kind = Kind::Started});
    REQUIRE(bench.wifi.is_from_setup({127, 0, 0, 1}));
    for (const char* const address : {"/fw-upload-stm", "/fw-upload"}) {
        CHECK(bench.send(HTTP_POST, address, "file"));
        CHECK(web_library().status == "404 Not Found");
    }
    CHECK(bench.send(HTTP_GET, "/ota-progress"));
    CHECK(web_library().status == "302 Found");
    CHECK(bench.extra_calls == 0);
    CHECK(bench.unit.chip_program.empty());
}

}  // namespace
