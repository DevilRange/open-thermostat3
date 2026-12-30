// The requests of an update (F08, sections 8 and 9): who gets which answer, and that the connection is left clean. What
// the task makes of them is tested in tests/device/ and in core/.
#include "ot3/update_device/web_requests.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <optional>
#include <string>
#include <utility>

#include "nothing_known.h"
#include "ot3/board/time.h"
#include "web_double.h"

namespace {

using ot3::test::kNoRequest;
using ot3::update::Arrival;
using ot3::update::LockHolder;
using ot3::update::Orders;
using ot3::update::Progress;
using ot3::update::Refusal;
using ot3::update::Request;
using ot3::update::RequestHead;
using ot3::update::UpdateLock;
using ot3::update::UpdateState;
using ot3::update::Upload;
using ot3::update::WebRequests;
using ot3::update_test::begin_request;
using ot3::update_test::begin_second_request;
using ot3::update_test::web;

/// The task `OTA`, which only takes the orders here.
class Task final : public Orders {
public:
    ~Task() = default;
    [[nodiscard]] UpdateLock& lock() override { return lock_; }
    [[nodiscard]] bool make_ready() override { return has_memory; }
    void receive(Upload& new_upload) override { upload = &new_upload; }
    void go_back(Request& new_request) override { way_back = &new_request; }
    void close_notice() override { ++closed; }
    [[nodiscard]] bool look_for_previous() override { return ot3::board::now_ms() >= looks_until_ms; }
    [[nodiscard]] UpdateState state() const override {
        return {
            .installed = {},
            .is_previous_known = ot3::board::now_ms() >= looks_until_ms,
            .previous = {},
            .slot_bytes = 0,
            .trial_seconds_left = 0,
            .last = {},
            .returns_by_itself = true,
        };
    }
    [[nodiscard]] Progress::Text progress_text() const override {
        Progress::Text text;
        (void)text.append("run:7:1.3.0");
        return text;
    }

    Upload* upload = nullptr;
    Request* way_back = nullptr;
    int closed = 0;
    bool has_memory = true;
    std::uint32_t looks_until_ms = 0;

private:
    UpdateLock lock_;
};

struct Bench {
    Task task;
    WebRequests requests{task};
};

/// A request from the home network, as the pages send it.
RequestHead head_with(const char* type, std::optional<std::size_t> length) {
    return {
        .sender = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xFF, 192, 168, 7, 20},
        .host = "thermostat.local",
        .origin = "http://thermostat.local",
        .content_type = type,
        .length = length,
        .is_in_setup = false,
    };
}
RequestHead file_head(std::size_t length) {
    return head_with("application/octet-stream", length);
}
RequestHead order_head(std::size_t length) {
    return head_with("application/json", length);
}

bool answered(const char* status, const std::string& code) {
    return web().answers == 1 && web().status.starts_with(status) &&
           web().text.find("\"" + code + "\"") != std::string::npos;
}

}  // namespace

namespace ot3::board {
std::uint32_t now_ms() {
    return web().now_ms;
}
void wait_ms(std::uint32_t milliseconds) {
    web().now_ms += milliseconds;
}
}  // namespace ot3::board

TEST_CASE("a file goes to the task with its lock; the answer comes later and the connection stays usable") {
    Bench bench;
    begin_request("/fw-upload", std::string(2000, 'x'), 2000);
    REQUIRE(bench.requests.upload(&web().request, file_head(2000)));
    CHECK(web().answers == 0);
    CHECK(bench.task.lock().holder() == LockHolder::File);
    REQUIRE(bench.task.upload != nullptr);
    Upload& upload = *bench.task.upload;
    CHECK(upload.file_bytes() == 2000);
    CHECK_FALSE(upload.removes_extras());

    std::array<std::uint8_t, 512> room{};
    std::size_t received = 0;
    while (received < 2000) {
        const Arrival arrival = upload.receive(room);
        REQUIRE(arrival.kind == Arrival::Kind::Bytes);
        received += arrival.bytes;
    }
    CHECK(received == 2000);
    const std::uint32_t before_ms = web().now_ms;
    upload.accept("1.3.0");
    CHECK(web().now_ms == before_ms);
    CHECK(web().status == "200 OK");
    CHECK(web().type == "application/json");
    CHECK(web().text == R"({"ok":true,"id":"1.3.0"})");
    CHECK(web().completed == 1);
}

TEST_CASE("a file that is refused in the middle: the rest is read away, so it is not taken for the next request") {
    Bench bench;
    begin_request("/fw-upload", std::string(90'000, 'x'), 90'000);
    REQUIRE(bench.requests.upload(&web().request, file_head(90'000)));
    std::array<std::uint8_t, 512> room{};
    CHECK(bench.task.upload->receive(room).bytes == 512);
    bench.task.upload->refuse(Refusal{.code = "damaged", .http_status = 400, .text = "The file is damaged."});
    CHECK(answered("400", "damaged"));
    CHECK(web().now_ms <= 1);  // the answer waits for nothing, and with it the lock is free
    CHECK(web().completed == 0);
    bench.task.upload->finish();
    CHECK(web().body.empty());
    CHECK(web().cut_connections == 0);
    CHECK(web().completed == 1);
}

TEST_CASE(
    "while the rest of a refused file still comes, the next file is taken, and none of the two disturbs the other") {
    Bench bench;
    begin_request("/fw-upload", std::string(90'000, 'x'), 90'000);
    REQUIRE(bench.requests.upload(&web().request, file_head(90'000)));
    std::array<std::uint8_t, 700> room{};
    CHECK(bench.task.upload->receive(room).bytes == 700);
    bench.task.upload->refuse(Refusal{.code = "chip", .http_status = 400, .text = "Another chip."});
    bench.task.lock().release(LockHolder::File);

    begin_second_request("/fw-upload?removeExtras=1", std::string(2000, 'y'), 2000);
    REQUIRE(bench.requests.upload(&web().request, file_head(2000)));
    CHECK(web().answers == 0);
    bench.task.upload->finish();
    CHECK(web().earlier->body.empty());
    CHECK(web().earlier->copy == nullptr);
    CHECK(web().completed == 1);
    CHECK(web().body.size() == 2000);

    CHECK(bench.task.upload->file_bytes() == 2000);
    CHECK(bench.task.upload->removes_extras());
    std::size_t received = 0;
    while (received < 2000) {
        const Arrival arrival = bench.task.upload->receive(room);
        REQUIRE(arrival.kind == Arrival::Kind::Bytes);
        CHECK(room[0] == 'y');
        received += arrival.bytes;
    }
    bench.task.upload->accept("1.3.0");
    CHECK(web().text == R"({"ok":true,"id":"1.3.0"})");
    CHECK(web().completed == 2);
    CHECK(web().cut_connections == 0);
}

TEST_CASE("a browser that goes silent or away holds up nobody, and the request is given back") {
    for (const bool closes : {false, true}) {
        CAPTURE(closes);
        Bench bench;
        begin_request("/fw-upload", "abc", 5000);
        web().closes_after_body = closes;
        REQUIRE(bench.requests.upload(&web().request, file_head(5000)));
        std::array<std::uint8_t, 512> room{};
        CHECK(bench.task.upload->receive(room).bytes == 3);
        CHECK(bench.task.upload->receive(room).kind == (closes ? Arrival::Kind::Closed : Arrival::Kind::Silence));
        bench.task.upload->refuse(ot3::update::kLost);
        bench.task.upload->finish();
        CHECK(web().completed == 1);
        CHECK(web().cut_connections == 1);
        CHECK(web().now_ms < 12'000);
    }
}

TEST_CASE("the wish to remove our own settings is in the address of a file") {
    for (const auto& [address, wanted] :
         {std::pair{"/fw-upload?removeExtras=1", true}, std::pair{"/fw-upload?a=b&removeExtras=1", true},
          std::pair{"/fw-upload?removeExtras=0", false}, std::pair{"/fw-upload?removeExtras=true", false},
          std::pair{"/fw-upload?removeExtras=11111", false}, std::pair{"/fw-upload?removeExtra=1", false},
          std::pair{"/fw-upload?", false}}) {
        CAPTURE(address);
        Bench bench;
        begin_request(address, "", 10);
        REQUIRE(bench.requests.upload(&web().request, file_head(10)));
        CHECK(bench.task.upload->removes_extras() == wanted);
    }
}

TEST_CASE("only one at a time: whoever comes second is told so, and the first keeps the lock") {
    Bench bench;
    REQUIRE(bench.task.lock().try_take(LockHolder::Stm32));
    begin_request("/fw-upload", std::string(3000, 'x'), 3000);
    CHECK(bench.requests.upload(&web().request, file_head(3000)));
    CHECK(answered("409", "busy"));
    CHECK(web().body.empty());
    CHECK(bench.task.upload == nullptr);
    begin_request("/ota-back", "{}", 2);
    CHECK(bench.requests.go_back(&web().request, order_head(2)));
    CHECK(answered("409", "busy"));
    CHECK(bench.task.way_back == nullptr);
    CHECK(bench.task.lock().holder() == LockHolder::Stm32);
}

TEST_CASE("a refused file is read away for a second at most; then the connection is closed") {
    Bench bench;
    REQUIRE(bench.task.lock().try_take(LockHolder::File));
    begin_request("/fw-upload", std::string(3'000'000, 'x'), 3'000'000);
    CHECK_FALSE(bench.requests.upload(&web().request, file_head(3'000'000)));
    CHECK(answered("409", "busy"));
    CHECK(web().now_ms <= 1001);
}

TEST_CASE("without memory for the task nothing is taken over, and the lock is free again") {
    Bench bench;
    bench.task.has_memory = false;
    begin_request("/fw-upload", "", 0);
    CHECK(bench.requests.upload(&web().request, file_head(10)));
    CHECK(answered("503", "memory"));
    CHECK(bench.task.lock().holder() == LockHolder::Nobody);
    begin_request("/ota-back", "{}", 2);
    CHECK(bench.requests.go_back(&web().request, order_head(2)));
    CHECK(answered("503", "memory"));
    CHECK(bench.task.lock().holder() == LockHolder::Nobody);
    CHECK(bench.task.upload == nullptr);
    CHECK(bench.task.way_back == nullptr);
}

TEST_CASE("without memory for the request the lock is free again") {
    Bench bench;
    begin_request("/fw-upload", "", 0);
    web().has_memory = false;
    CHECK(bench.requests.upload(&web().request, file_head(10)));
    CHECK(answered("503", "memory"));
    CHECK(bench.task.lock().holder() == LockHolder::Nobody);
    begin_request("/ota-back", "{}", 2);
    web().has_memory = false;
    CHECK(bench.requests.go_back(&web().request, order_head(2)));
    CHECK(answered("503", "memory"));
    CHECK(bench.task.lock().holder() == LockHolder::Nobody);
}

TEST_CASE("the way back: with and without the wish to remove our own settings") {
    for (const auto& [body, wanted] :
         {std::pair{"", false}, std::pair{"{}", false}, std::pair{R"({"removeExtras":true})", true}}) {
        CAPTURE(body);
        Bench bench;
        const std::string text = body;
        begin_request("/ota-back", text, text.size());
        web().most_at_once = 5;
        REQUIRE(bench.requests.go_back(&web().request, order_head(text.size())));
        CHECK(bench.task.lock().holder() == LockHolder::GoingBack);
        REQUIRE(bench.task.way_back != nullptr);
        CHECK(bench.task.way_back->removes_extras() == wanted);
        const std::uint32_t before_ms = web().now_ms;
        bench.task.way_back->accept("1.2.0");
        CHECK(web().now_ms == before_ms);
        CHECK(web().cut_connections == 0);
        CHECK(web().text == R"({"ok":true,"id":"1.2.0"})");
        CHECK(web().completed == 1);
    }
}

TEST_CASE("a refused order keeps its connection until the lock is free, so the next request on it never hears busy") {
    Bench bench;
    begin_request("/ota-back", "{}", 2);
    REQUIRE(bench.requests.go_back(&web().request, order_head(2)));
    bench.task.way_back->refuse(ot3::update::kNoPrevious);
    CHECK(answered("404", "none"));
    CHECK(web().completed == 0);
    bench.task.way_back->finish();
    CHECK(web().completed == 1);
    CHECK(web().cut_connections == 0);

    bench.task.lock().release(LockHolder::GoingBack);
    begin_request("/fw-upload", "abc", 3);
    REQUIRE(bench.requests.upload(&web().request, file_head(3)));
    std::array<std::uint8_t, 512> room{};
    CHECK(bench.task.upload->receive(room).bytes == 3);  // the whole file, so nothing is left to read
    bench.task.upload->refuse(ot3::update::kLost);
    CHECK(web().completed == 0);
    bench.task.upload->finish();
    CHECK(web().completed == 1);
}

TEST_CASE("the way back: what cannot be read is refused before anything is done") {
    const std::string longer = R"({"removeExtras":true,"a":")" + std::string(200, 'a') + "\"}";
    for (const std::string& body : {std::string("true"), std::string("{"), longer}) {
        CAPTURE(body);
        Bench bench;
        begin_request("/ota-back", body, body.size());
        CHECK(bench.requests.go_back(&web().request, order_head(body.size())) == (body != longer));
        CHECK(answered("400", "json"));
        CHECK(bench.task.way_back == nullptr);
        CHECK(bench.task.lock().holder() == LockHolder::Nobody);
    }
    Bench bench;
    begin_request("/ota-back", R"({"remove)", 21);  // the rest never comes
    CHECK_FALSE(bench.requests.go_back(&web().request, order_head(21)));
    CHECK(answered("400", "json"));
    CHECK(bench.task.lock().holder() == LockHolder::Nobody);
    CHECK(web().now_ms < 5000);
}

TEST_CASE("the rules for the sender hold for every request that changes something") {
    Bench bench;
    RequestHead foreign = file_head(10);
    foreign.origin = "http://example.com";
    begin_request("/fw-upload", "0123456789", 10);
    CHECK(bench.requests.upload(&web().request, foreign));
    CHECK(answered("403", "foreign"));
    CHECK(web().body.empty());
    foreign.content_type = "application/json";
    begin_request("/ota-back", "{}", 2);
    CHECK(bench.requests.go_back(&web().request, foreign));
    CHECK(answered("403", "foreign"));
    begin_request("/ota-seen", "{}", 2);
    CHECK(bench.requests.close(&web().request, foreign));
    CHECK(answered("403", "foreign"));
    begin_request("/ota-back", "{}", 2);
    CHECK(bench.requests.go_back(&web().request, head_with("text/plain", 2)));
    CHECK(answered("415", "type"));
    CHECK(bench.task.lock().holder() == LockHolder::Nobody);
    CHECK(bench.task.closed == 0);
}

TEST_CASE("the notice is closed, and state and progress are read") {
    Bench bench;
    begin_request("/ota-seen", "{}", 2);
    CHECK(bench.requests.close(&web().request, order_head(2)));
    CHECK(web().text == "{}");
    CHECK(web().body.empty());
    CHECK(bench.task.closed == 1);
    begin_request("/ota-progress", "", 0);
    CHECK(bench.requests.progress(&web().request, kNoRequest));
    CHECK(web().type == "text/plain");
    CHECK(web().text == "run:7:1.3.0");
    for (const bool has_password : {false, true}) {
        bench.requests.note_password(has_password);
        begin_request("/ota-state", "", 0);
        CHECK(bench.requests.state(&web().request, kNoRequest));
        CHECK(web().text.find(has_password ? R"("password":true)" : R"("password":false)") != std::string::npos);
    }
}

TEST_CASE("the first answer about the versions waits for the look into the other slot, but not for ever") {
    for (const std::uint32_t look_ms : {0U, 400U, 1400U, 60'000U}) {
        CAPTURE(look_ms);
        Bench bench;
        bench.task.looks_until_ms = look_ms;
        begin_request("/ota-state", "", 0);
        CHECK(bench.requests.state(&web().request, kNoRequest));
        CHECK(web().now_ms >= std::min(look_ms, 1500U));
        CHECK(web().now_ms <= std::min(look_ms + 50, 1600U));
        CHECK((web().text.find(R"("previous":null,"looking":true,)") != std::string::npos) == (look_ms > 1500));
    }
}
