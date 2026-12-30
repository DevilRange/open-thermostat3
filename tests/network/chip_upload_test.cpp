#include "chip_upload.h"

#include <doctest/doctest.h>

#include <initializer_list>
#include <optional>
#include <string_view>
#include <vector>

#include "json.h"
#include "nothing_known.h"
#include "web_bench.h"
#include "web_unit.h"

/// The program of the STM32 over the web page, and what must not happen at the same time.
namespace {

using ot3::network::Answer;
using ot3::network::ChipUpload;
using ot3::network::ContentType;
using ot3::network::kLongestChipProgram;
using ot3::network::StmUpdate;
using ot3::test::TestUnit;
using ot3::test::WebBench;
using ot3::update::LockHolder;
using ot3::update::RequestHead;

/// From a browser at 192.168.1.20, as the original's page sends it: without a type.
RequestHead from_home(std::size_t length) {
    RequestHead head = ot3::test::kNoRequest;
    head.sender = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xFF, 192, 168, 1, 20};
    head.host = "192.168.1.30";
    head.length = length;
    return head;
}

struct Bench {
    TestUnit unit{ot3::Deviations{}};

    /// The whole request with a file that arrives completely.
    Answer upload(const std::vector<char>& file) {
        ChipUpload request(unit);
        const std::optional<Answer> refusal = request.begin(from_home(file.size()));
        return refusal.has_value() ? *refusal : request.install(file);
    }
};

TEST_CASE("B26, B112: the answer to an update of the STM32 is its real result") {
    Bench bench;
    const std::vector<char> file = {'\x00', '\x20', '\x7F', '\xFF'};
    const Answer good = bench.upload(file);
    CHECK(good.status == 200);
    CHECK(good.text == "File uploaded successfully");
    CHECK(bench.unit.chip_program == std::vector<std::uint8_t>{0x00, 0x20, 0x7F, 0xFF});

    bench.unit.chip_result = StmUpdate::Failed;  // the chip refuses or falls silent
    const Answer failed = bench.upload(file);
    CHECK(failed.status == 500);
    CHECK(failed.type == ContentType::Text);
    CHECK(failed.text == "The co-processor could not be written. Upload the file again.");

    bench.unit.chip_result = StmUpdate::Busy;  // the panel has the lines
    CHECK(bench.upload(file).status == 409);
}

TEST_CASE("a file for the STM32 has 1 to 65536 bytes, and its length is known before") {
    Bench bench;
    CHECK(bench.upload(std::vector<char>(kLongestChipProgram)).status == 200);
    bench.unit.chip_program.clear();
    CHECK(bench.upload(std::vector<char>(kLongestChipProgram + 1)).status == 400);
    CHECK(bench.upload({}).status == 400);
    RequestHead unknown = from_home(0);
    unknown.length.reset();
    CHECK(ChipUpload(bench.unit).begin(unknown)->status == 411);
    CHECK(bench.unit.chip_program.empty());
    CHECK(bench.unit.lock.holder() == LockHolder::Nobody);
}

TEST_CASE("other pages and other networks cannot send a program for the STM32") {
    Bench bench;
    RequestHead other_page = from_home(100);
    other_page.origin = "http://example.com";
    RequestHead other_network = from_home(100);
    other_network.sender.back() = 1;
    other_network.sender.at(12) = 203;
    RequestHead other_name = from_home(100);
    other_name.host = "thermostat.example.com";
    for (const RequestHead& head : {other_page, other_network, other_name}) {
        const std::optional<Answer> refusal = ChipUpload(bench.unit).begin(head);
        REQUIRE(refusal.has_value());
        CHECK(refusal->status == 403);
        CHECK(refusal->type == ContentType::Text);
    }
    RequestHead form = from_home(100);
    form.content_type = "multipart/form-data";
    CHECK(ChipUpload(bench.unit).begin(form)->status == 415);
    RequestHead ours = from_home(100);
    ours.origin = "http://192.168.1.30";
    ours.content_type = "application/octet-stream";
    CHECK_FALSE(ChipUpload(bench.unit).begin(ours).has_value());
}

TEST_CASE("nothing else updates, restores or resets while the STM32 is updated, and the other way round") {
    Bench bench;
    static_cast<void>(bench.upload({'x'}));
    CHECK(bench.unit.holder_during_update == LockHolder::Stm32);
    CHECK(bench.unit.lock.holder() == LockHolder::Nobody);
    {
        ChipUpload incomplete(bench.unit);
        CHECK_FALSE(incomplete.begin(from_home(100)).has_value());
        CHECK(bench.unit.lock.holder() == LockHolder::Stm32);
        CHECK(bench.upload({'x'}).status == 409);
        CHECK(bench.unit.lock.holder() == LockHolder::Stm32);  // the second one has not taken it away
    }
    CHECK(bench.unit.lock.holder() == LockHolder::Nobody);  // the file did not come

    bench.unit.chip_program.clear();
    for (const LockHolder other : {LockHolder::File, LockHolder::GoingBack, LockHolder::Reset, LockHolder::Backup}) {
        REQUIRE(bench.unit.lock.try_take(other));
        const Answer refusal = bench.upload({'x'});
        CHECK(refusal.status == 409);
        CHECK(refusal.text == "Another update is running.");
        CHECK(bench.unit.lock.holder() == other);
        bench.unit.lock.release(other);
    }
    CHECK(bench.unit.chip_program.empty());
}

/// As the page sends it.
Answer post_json(WebBench& bench, std::string_view path) {
    return bench.send({
        .method = ot3::network::Method::Post,
        .path = path,
        .content_type = "application/json",
        .body = "{}",
    });
}

TEST_CASE("resets and a restore are refused during an update") {
    WebBench bench;
    REQUIRE(bench.unit.lock.try_take(LockHolder::File));
    for (const char* const path : {"/reset-config", "/reset-wifi", "/upload-config"}) {
        const Answer refusal = post_json(bench, path);
        CHECK(refusal.status == 409);
        const ot3::json::Value text = ot3::json::parse(refusal.text);
        CHECK(text["error"].text() == "busy");
        CHECK(text["text"].text() == "Another update is running.");
    }
    CHECK_FALSE(bench.unit.reset_kind.has_value());
    CHECK(bench.unit.lock.holder() == LockHolder::File);
    CHECK(post_json(bench, "/save-config").status == 200);  // a setting is no danger
}

TEST_CASE("after a reset nothing can begin until the restart; after a restore it can") {
    WebBench bench;
    CHECK(post_json(bench, "/upload-config").status == 200);
    CHECK(bench.unit.lock.holder() == LockHolder::Nobody);

    bench.unit.is_busy = true;
    CHECK(post_json(bench, "/reset-wifi").status == 503);
    CHECK(bench.unit.lock.holder() == LockHolder::Nobody);  // it was not carried out
    bench.unit.is_busy = false;

    CHECK(post_json(bench, "/reset-wifi").status == 200);
    CHECK(bench.unit.lock.holder() == LockHolder::Reset);
    CHECK(post_json(bench, "/upload-config").status == 409);
    CHECK(post_json(bench, "/reset-wifi").status == 200);  // a second tap
    CHECK(bench.unit.lock.holder() == LockHolder::Reset);
}

}  // namespace
