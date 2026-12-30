#include "json.h"

#include <doctest/doctest.h>

#include <cstdint>

namespace {

using ot3::json::parse;
using ot3::json::Value;

TEST_CASE("JSON: every kind of value") {
    const Value value = parse(R"( {"a": [1, -2.5, 1e3, true, false, null], "b": {"c": "text"}, "d": [], "e": {}} )");
    REQUIRE(value["a"].items().size() == 6);
    CHECK(value["a"][0].integer<int>() == 1);
    CHECK(value["a"][1].number() == -2.5);
    CHECK(value["a"][2].number() == 1000.0);
    CHECK(value["a"][3].integer<int>() == 1);
    CHECK(value["a"][4].type() == Value::Type::Bool);
    CHECK(value["a"][5].is_null());
    CHECK(value["b"]["c"].text() == "text");
    CHECK(value["d"].items().empty());
    CHECK(value["e"].members().empty());
    CHECK(value.find("x") == nullptr);
    CHECK(value.members()[1].first == "b");
}

TEST_CASE("JSON: numbers keep all bits a vector uses") {
    CHECK(parse("4294967295").integer<std::uint32_t>() == 4294967295U);
    CHECK(parse("4320016001").number() == 4320016001.0);
    CHECK(parse("-128").integer<std::int8_t>() == -128);
    CHECK_THROWS((void)parse("4294967296").integer<std::uint32_t>());
    CHECK(parse("9007199254740992").integer<std::uint64_t>() == 9007199254740992U);
    CHECK_THROWS((void)parse("9007199254740994").integer<std::uint64_t>());
    CHECK_THROWS((void)parse("-1").integer<std::uint64_t>());
    CHECK(parse("-9007199254740992").integer<std::int64_t>() == -9007199254740992);
    CHECK_THROWS((void)parse("1.5").integer<int>());
}

TEST_CASE("JSON: escapes in strings") {
    CHECK(parse(R"("a\"b\\c\/\n\t\r\b\f\u0041")").text() == "a\"b\\c/\n\t\r\b\fA");
    CHECK_THROWS(parse(R"("\u00e4")"));
    CHECK_THROWS(parse(R"("\u00")"));
    CHECK_THROWS(parse(R"("\x")"));
}

TEST_CASE("JSON: broken text is refused") {
    for (const char* text : {"", " ", "[1", "[1,]", "[1 2]", "{\"a\" 1}", "{a: 1}", "{\"a\": 1,}", "\"open", "tru",
                             "nul", "1 2", "]", "-"}) {
        CAPTURE(text);
        CHECK_THROWS(parse(text));
    }
}

TEST_CASE("JSON: a wrong expectation is an error, not a default value") {
    const Value value = parse(R"({"a": [1], "s": "1"})");
    CHECK_THROWS((void)value["b"]);
    CHECK_THROWS((void)value["a"][1]);
    CHECK_THROWS((void)value["a"]["x"]);
    CHECK_THROWS((void)value["s"].number());
    CHECK_THROWS((void)value["a"].text());
    CHECK_THROWS((void)value["s"].items());
    CHECK_THROWS(ot3::json::load("/no/such/file.json"));
}

}  // namespace
