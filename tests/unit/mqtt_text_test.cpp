#include "ot3/mqtt_text.h"

#include <doctest/doctest.h>

#include <array>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <span>
#include <string>
#include <string_view>

#include "json.h"
#include "ot3/json_reader.h"

namespace {

using ot3::JsonCursor;
using ot3::mqtt::JsonWriter;
using ot3::mqtt::TextWriter;
using enum ot3::JsonReading;

struct Bench {
    std::array<char, 64> buffer{};
    JsonWriter json{buffer};

    [[nodiscard]] std::string result() const { return std::string(json.result().value_or("too long")); }
};

TEST_CASE("a text that fits exactly is given, one more character makes it nothing") {
    std::array<char, 5> buffer{};
    TextWriter out(buffer);
    out.put("ab");
    out.put_whole(-12);
    CHECK(out.text() == "ab-12");
    out.put("");
    CHECK(out.text() == "ab-12");
    out.put('x');
    CHECK_FALSE(out.text().has_value());
}

TEST_CASE("after a piece that did not fit nothing else is written, even if it would fit") {
    std::array<char, 4> buffer{'.', '.', '.', '.'};
    TextWriter out(buffer);
    out.put("ab");
    out.put("cde");
    out.put('x');
    CHECK_FALSE(out.text().has_value());
    CHECK(std::string_view(buffer.data(), buffer.size()) == "ab..");
}

TEST_CASE("the largest whole numbers are written completely") {
    std::array<char, 20> buffer{};
    TextWriter out(buffer);
    out.put_whole(std::numeric_limits<std::int64_t>::min());
    CHECK(out.text() == "-9223372036854775808");
}

TEST_CASE("commas stand between members and items and nowhere else") {
    Bench bench;
    bench.json.open('{');
    bench.json.name("a").open('[');
    bench.json.close(']');
    bench.json.name("b").open('[');
    bench.json.whole(1);
    bench.json.flag(true);
    bench.json.flag(false);
    bench.json.null();
    bench.json.open('{');
    bench.json.close('}');
    bench.json.close(']');
    bench.json.name("c").text("x");
    bench.json.close('}');
    CHECK(bench.result() == R"({"a":[],"b":[1,true,false,null,{}],"c":"x"})");
}

TEST_CASE("names and texts are joined from their parts") {
    Bench bench;
    bench.json.open('{');
    bench.json.joined_name("ab", "c").joined_text("1", "2", "3", "4");
    bench.json.close('}');
    CHECK(bench.result() == R"({"abc":"1234"})");
}

TEST_CASE("texts are escaped so that a reader gives them back") {
    Bench bench;
    const std::string text = "a\"b\\c\n\x01\x1f z";
    bench.json.text(text);
    CHECK(bench.result() == R"("a\"b\\c\u000a\u0001\u001f z")");
    CHECK(ot3::json::parse(bench.result()).text() == text);
}

TEST_CASE("numbers are written as short as possible and null stands for what is no number") {
    Bench bench;
    bench.json.open('[');
    bench.json.number(20.4F);
    bench.json.number(-0.5F);
    bench.json.number(80.0F);
    bench.json.number(std::numeric_limits<float>::quiet_NaN());
    bench.json.number(std::numeric_limits<float>::infinity());
    bench.json.close(']');
    CHECK(bench.result() == "[20.4,-0.5,80,null,null]");
}

TEST_CASE("a value of other JSON text is copied without its blanks") {
    Bench bench;
    bench.json.open('[');
    bench.json.copy(JsonCursor(R"({ "a" : [ 1 , 2 ] })", AsTheOriginal).value());
    bench.json.whole(3);
    bench.json.close(']');
    CHECK(bench.result() == R"([{"a":[1,2]},3])");
}

TEST_CASE("a copied value that does not fit makes the text nothing") {
    std::array<char, 12> buffer{};
    JsonWriter json(buffer);
    json.copy(JsonCursor(R"({"a":[1,2,3]})", AsTheOriginal).value());
    CHECK_FALSE(json.result().has_value());
}

TEST_CASE("a text with one decimal is the same as that of the C library") {
    // Every value that OpenTherm can send, and values between two of them.
    for (int raw = -32768; raw < 32768; ++raw) {
        for (const float divisor : {256.0F, 20.0F, 7.0F}) {
            const float value = static_cast<float>(raw) / divisor;
            std::array<char, 32> expected{};
            std::array<char, 32> buffer{};
            const int length = std::snprintf(expected.data(), expected.size(), "\"%.1f\"", static_cast<double>(value));
            JsonWriter json(buffer);
            json.tenths_text(value);
            REQUIRE(json.result() == std::string_view(expected.data(), static_cast<std::size_t>(length)));
        }
    }
}

TEST_CASE("a text with one decimal keeps the sign of a zero, as the C library does") {
    std::array<char, 32> buffer{};
    JsonWriter json(buffer);
    json.tenths_text(-0.0F);
    CHECK(json.result() == R"("-0.0")");
}

TEST_CASE("a text with one decimal needs a number that can be measured") {
    for (const float value :
         {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), -1e16F}) {
        std::array<char, 32> buffer{};
        JsonWriter json(buffer);
        json.tenths_text(value);
        CHECK(json.result() == "null");
    }
}

}  // namespace
