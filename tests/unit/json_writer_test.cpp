#include "ot3/json_writer.h"

#include <doctest/doctest.h>

#include <array>
#include <optional>
#include <string>
#include <string_view>

#include "ot3/json_reader.h"

namespace {

using enum ot3::JsonReading;

std::string rewritten(std::string_view text) {
    std::array<char, 256> target{};
    const auto length = ot3::write_compact(ot3::JsonCursor(text, AsTheOriginal).value(), target, AsTheOriginal);
    return length.has_value() ? std::string(target.data(), *length) : "no room";
}

TEST_CASE("no blanks, double quotes, escapes resolved") {
    CHECK(rewritten("{ \"a b\" :\t[ 1 , \"c \\\" d\\\\\" , 2 ] }") == R"({"a b":[1,"c \" d\\",2]})");
    CHECK(rewritten("{'a':'b\"c',d:'e\\'f'}") == R"({"a":"b\"c","d":"e'f"})");
    CHECK(rewritten(R"(["\u00e4\/\n\u0000"])") == "[\"\u00e4/\\n\\u0000\"]");
    CHECK(rewritten("[ [ ], { }, [[1], 2] ]") == "[[],{},[[1],2]]");
}

TEST_CASE("simple values") {
    CHECK(rewritten(" 'x' ") == "\"x\"");
    CHECK(rewritten("false") == "false");
    CHECK(rewritten("[true,null]") == "[true,null]");
}

TEST_CASE("an object with more than 64 names is refused") {
    std::string names;
    for (int i = 0; i < 64; ++i) {
        names += (i == 0 ? "\"n" : ",\"n") + std::to_string(i) + "\":1";
    }
    std::array<char, 1024> target{};
    CHECK(ot3::write_compact(ot3::JsonCursor("{" + names + "}", AsTheOriginal).value(), target, AsTheOriginal)
              .has_value());
    CHECK_FALSE(
        ot3::write_compact(ot3::JsonCursor("{" + names + ",\"x\":1}", AsTheOriginal).value(), target, AsTheOriginal)
            .has_value());
}

TEST_CASE("numbers in their shortest form") {
    CHECK(rewritten("[21.50,2.10e1,+5,-0.5,-9223372036854775807]") == "[21.5,21,5,-0.5,-9223372036854775807]");
    CHECK(rewritten("[2.1,21.3,0.008,-1.2]") == "[2.1,21.3,0.008,-1.2]");
    CHECK(rewritten("[4.9999999,20.123456789,1.0009765625]") == "[4.9999999,20.12345679,1.000977]");
    CHECK(rewritten("[1e7,12345678.9,0.00001,-0.0]") == "[1e7,1.23456789e7,1e-5,0]");
    CHECK(rewritten("[1e39,-1e999]") == "[null,null]");
}

TEST_CASE("equal names: the place of the first, the value of the last") {
    CHECK(rewritten(R"({"mo":[1],"tu":[],"mo":[2]})") == R"({"mo":[2],"tu":[]})");
    CHECK(rewritten(R"({"a":1,"b":{"a":2},"\u0061":3,'a':4})") == R"({"a":4,"b":{"a":2}})");
    CHECK(rewritten(R"([{"a":1,"a":2},{"a":3}])") == R"([{"a":2},{"a":3}])");
}

TEST_CASE("a broken value ends at the break, and what is open is closed") {
    CHECK(rewritten(R"({"mo":[{"t":"06:00","v":21)") == R"({"mo":[{"t":"06:00","v":21}]})");
    CHECK(rewritten("[1,") == "[1,null]");
    CHECK(rewritten("[ ") == "[]");
    CHECK(rewritten("[x") == "[null]");
    CHECK(rewritten("{a:5,b:1.5-3,c:1}") == R"({"a":5,"b":null})");
    CHECK(rewritten("{a:['b") == R"({"a":[null]})");
    CHECK(rewritten("{a:1,b") == R"({"a":1})");
    CHECK(rewritten("{a:1,b:") == R"({"a":1,"b":null})");
    CHECK(rewritten("{a:[1,2 3],b:4}") == R"({"a":[1,2]})");
    CHECK(rewritten("{a:tr,b:4}") == R"({"a":true})");
}

TEST_CASE("nesting: the first level that is too deep is left empty") {
    const std::size_t deepest = ot3::JsonCursor::kDeepest;
    const std::string good = std::string(deepest, '[') + std::string(deepest, ']');
    CHECK(rewritten(good) == good);
    CHECK(rewritten(std::string(deepest + 3, '[') + "1") ==
          std::string(deepest + 1, '[') + std::string(deepest + 1, ']'));
}

TEST_CASE("a text that does not fit is refused, not cut") {
    std::array<char, 3> target{};
    CHECK(ot3::write_compact(ot3::JsonCursor("[ 1 ]", AsTheOriginal).value(), target, AsTheOriginal) == 3);
    CHECK_FALSE(
        ot3::write_compact(ot3::JsonCursor("[ 12 ]", AsTheOriginal).value(), target, AsTheOriginal).has_value());
    CHECK_FALSE(
        ot3::write_compact(ot3::JsonCursor("[[1,2],[3]]", AsTheOriginal).value(), target, AsTheOriginal).has_value());
}

TEST_CASE("a text beyond the places that the writer can remember is refused") {
    const std::string body = "[" + std::string(70000, ' ') + "]";
    CHECK(rewritten(body) == "no room");
}

}  // namespace
