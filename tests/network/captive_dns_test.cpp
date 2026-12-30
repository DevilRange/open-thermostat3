#include "captive_dns.h"

#include <doctest/doctest.h>

#include <cstdint>
#include <string_view>
#include <vector>

#include "names.h"

namespace {

using ot3::network::answer_dns;
using ot3::network::Ipv4;
using ot3::network::kLongestDnsAnswer;
using Bytes = std::vector<std::uint8_t>;

constexpr Ipv4 kUnit = {192, 168, 4, 1};
constexpr std::uint8_t kTypeA = 1;
constexpr std::uint8_t kTypeAaaa = 28;

/// "example.com" as a phone asks for it.
Bytes question(std::uint8_t type) {
    Bytes bytes = {0x12, 0x34, 0x01, 0x00, 0, 1, 0, 0, 0, 0, 0, 0};
    for (const std::string_view label : {"example", "com"}) {
        bytes.push_back(static_cast<std::uint8_t>(label.size()));
        bytes.insert(bytes.end(), label.begin(), label.end());
    }
    bytes.insert(bytes.end(), {0, 0, type, 0, 1});
    return bytes;
}

Bytes answer(const Bytes& asked, std::size_t room = kLongestDnsAnswer) {
    Bytes bytes(room);
    bytes.resize(answer_dns(asked, kUnit, bytes));
    return bytes;
}

TEST_CASE("the portal's DNS: every name has the address of the unit") {
    const Bytes asked = question(kTypeA);
    Bytes expected = asked;
    expected[2] = 0x81;
    expected[3] = 0x80;
    expected[7] = 1;
    expected.insert(expected.end(), {0xC0, 12, 0, 1, 0, 1, 0, 0, 0, 10, 0, 4, 192, 168, 4, 1});
    CHECK(answer(asked) == expected);
    CHECK(answer(asked, expected.size() - 1).empty());
}

TEST_CASE("the portal's DNS: what follows the question is ignored, other kinds have no answer") {
    Bytes with_options = question(kTypeA);
    with_options[11] = 1;  // EDNS, as most phones send it
    with_options.insert(with_options.end(), {0, 0, 41, 4, 208, 0, 0, 0, 0, 0, 0});
    CHECK(answer(with_options) == answer(question(kTypeA)));
    const Bytes no_address = answer(question(kTypeAaaa));
    CHECK(no_address.size() == question(kTypeAaaa).size());
    CHECK(no_address[7] == 0);
}

TEST_CASE("the portal's DNS: no answer to what is no question") {
    for (std::size_t length = 0; length < question(kTypeA).size(); ++length) {
        Bytes cut = question(kTypeA);
        cut.resize(length);
        CHECK(answer(cut).empty());
    }
    Bytes is_answer = question(kTypeA);
    is_answer[2] = 0x81;
    CHECK(answer(is_answer).empty());
    Bytes two = question(kTypeA);
    two[5] = 2;
    CHECK(answer(two).empty());
    Bytes compressed = question(kTypeA);
    compressed[12] = 0xC0;
    CHECK(answer(compressed).empty());
}

TEST_CASE("the names of the unit") {
    const auto names = ot3::network::names_of({0xA0, 0xB1, 0xC2, 0x0D, 0xEE, 0x7F});
    CHECK(names.host.view() == "diyless-thermostat-0dee7f");
    CHECK(names.instance.view() == "DIYless Thermostat 0dee7f");
    CHECK(names.mac.view() == "A0:B1:C2:0D:EE:7F");
}

}  // namespace
