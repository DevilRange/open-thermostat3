// Everything that anybody near the unit can send while its open set-up network is there: DNS questions, the requests of
// the set-up page, and the names of the networks around. The driver answers in every order and refuses at random.
#include <fuzzer/FuzzedDataProvider.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "accepted.h"
#include "captive_dns.h"
#include "fuzz_check.h"
#include "ot3/json_reader.h"
#include "portal.h"
#include "radio_double.h"
#include "some_text.h"
#include "web_unit.h"

namespace {

using namespace ot3::test;
using ot3::network::ContentType;
using ot3::network::Method;
using ot3::network::Portal;
using ot3::network::RadioEvent;
using ot3::network::Request;
using ot3::network::Wifi;
using Attempt = ot3::network::Radio::Attempt;

Accepted dns_answered("DNS question answered");
Accepted credentials_taken("credentials taken");

constexpr std::size_t kLongestText = 900;  // more than the longest body
constexpr std::array<const char*, 9> kPaths = {
    "/",           "/api/scan",        "/api/configure", "/api/status",
    "/api/done",   "/connecttest.txt", "/generate_204",  "/save-config",
    "/reset-wifi",
};

struct Bench {
    explicit Bench(std::size_t buffer_size) : buffer(buffer_size) { wifi.start(unit.pass_ms); }

    TestUnit unit{ot3::Deviations{}};
    TestRadio radio;
    ot3::network::WifiPart wifi{radio, ot3::network::names_of({0xA0, 0xB1, 0xC2, 0x0D, 0xEE, 0x7F})};
    std::vector<char> buffer;
    Portal portal{unit, wifi, buffer};
};

void ask_dns(FuzzedDataProvider& input) {
    constexpr std::size_t kIdLength = 2;
    constexpr std::size_t kFlags = 2;
    constexpr unsigned kResponse = 0x80;
    using namespace std::string_view_literals;
    constexpr std::string_view kGood = "\x12\x34\1\0\0\1\0\0\0\0\0\0\7example\3com\0\0\1\0\1"sv;
    const std::string text = some_text(input, kGood, ot3::network::kLongestDnsQuestion);
    const std::vector<std::uint8_t> question(text.begin(), text.end());
    std::vector<std::uint8_t> answer(input.ConsumeIntegralInRange<std::size_t>(0, ot3::network::kLongestDnsAnswer));
    const std::size_t length = ot3::network::answer_dns(question, {192, 168, 4, 1}, answer);
    require(length <= answer.size());
    dns_answered.count_if(length > 0);
    if (length > 0) {
        require(std::equal(question.begin(), question.begin() + kIdLength, answer.begin()));
        require((question[kFlags] & kResponse) == 0 && (answer[kFlags] & kResponse) != 0);  // no answer to an answer
    }
}

void send_request(FuzzedDataProvider& input, Bench& bench) {
    constexpr std::size_t kLongestPath = 64;
    constexpr std::size_t kPasswordText = 80;
    const std::string path =
        input.ConsumeBool() ? input.PickValueInArray(kPaths) : input.ConsumeRandomLengthString(kLongestPath);
    std::string body = input.ConsumeRandomLengthString(kLongestText);
    if (input.ConsumeBool()) {
        body = R"({"ssid":")" + body + R"(","password":")" + input.ConsumeRandomLengthString(kPasswordText) + R"("})";
    }
    const Request request{
        .method = input.ConsumeBool() ? Method::Get : Method::Post,
        .path = path,
        .accept = {},
        .authorization = {},
        .content_type = {},
        .cookie = {},
        .body = body,
    };
    const auto refusal = bench.portal.refuse_early(request, body.size());
    require(refusal.has_value() || !Portal::reads_body(request) ||
            body.size() <= ot3::network::kLongestCredentialsBody);
    const auto answer = refusal.has_value() ? refusal : bench.portal.answer(request);
    if (!answer.has_value()) {
        require(bench.wifi.wifi().search() == Wifi::Search::Running);
        return;
    }
    require(answer->status >= 200 && answer->status <= 503);
    credentials_taken.count_if(path == "/api/configure" && answer->status == 200);
    require(answer->type != ContentType::Json || ot3::is_json(answer->text, ot3::JsonReading::AsTheOriginal));
}

void choose_what_the_driver_does(FuzzedDataProvider& input, Bench& bench) {
    constexpr std::size_t kMostAround = 24;  // more than the unit keeps
    constexpr std::size_t kLongestName = 32;
    bench.radio.attempt = input.PickValueInArray({Attempt::Begun, Attempt::Refused, Attempt::Unusable});
    bench.radio.stores = input.ConsumeBool();
    bench.radio.searches = input.ConsumeBool();
    bench.unit.is_busy = input.ConsumeBool();
    bench.radio.around.assign(input.ConsumeIntegralInRange<std::size_t>(0, kMostAround), {});
    for (ot3::network::SeenNetwork& network : bench.radio.around) {
        network.name.add(input.ConsumeRandomLengthString(kLongestName));
    }
    if (input.ConsumeBool()) {
        RadioEvent event;
        event.kind = input.PickValueInArray({
            RadioEvent::Kind::Started,
            RadioEvent::Kind::Linked,
            RadioEvent::Kind::LinkLost,
            RadioEvent::Kind::Addressed,
            RadioEvent::Kind::AddressLost,
            RadioEvent::Kind::SearchEnded,
        });
        event.reason = input.ConsumeIntegral<std::uint8_t>();
        event.worked = input.ConsumeBool();
        event.address = {192, 0, 2, 7};
        bench.radio.event = event;
    }
    bench.unit.pass_ms += input.ConsumeIntegral<std::uint16_t>();
}

/// What is stored changes only to the network that has given the unit an address last.
void pass(Bench& bench) {
    const std::string before{bench.radio.flash->name.view()};
    bench.wifi.pass(bench.unit.pass_ms);
    const std::string_view now = bench.radio.flash->name.view();
    require(now == before || (!now.empty() && now == bench.radio.proven));
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    constexpr std::size_t kMostSteps = 60;
    constexpr std::size_t kLargestBuffer = 4096;
    FuzzedDataProvider input(data, size);
    Bench bench(input.ConsumeIntegralInRange<std::size_t>(0, kLargestBuffer));
    const std::uint32_t settings = bench.unit.values.revision();
    for (std::size_t step = 0; step < kMostSteps && input.remaining_bytes() > 0; ++step) {
        choose_what_the_driver_does(input, bench);
        pass(bench);
        if (input.ConsumeBool()) {
            ask_dns(input);
        }
        send_request(input, bench);
    }
    // Nobody in the open network reaches anything but the Wi-Fi.
    require(bench.unit.values.revision() == settings);
    require(bench.unit.restart_after_ms == 0 && !bench.unit.reset_kind.has_value());
    return 0;
}
