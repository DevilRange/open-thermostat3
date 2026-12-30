#include "ot3/json_reader.h"

#include <doctest/doctest.h>

#include <array>
#include <bit>
#include <cmath>
#include <optional>
#include <string>
#include <string_view>

#include "ot3/json_number.h"
#include "ot3/json_text.h"

namespace {

using ot3::JsonValue;
using Type = ot3::JsonValue::Type;
using enum ot3::JsonReading;

JsonValue read(std::string_view text) {
    return ot3::JsonCursor(text, AsTheOriginal).value();
}

std::optional<std::string> decoded(std::string_view raw) {
    std::array<char, 32> target{};
    const auto length = ot3::decode_text({.type = Type::Text, .raw = raw}, target);
    return length.has_value() ? std::optional(std::string(target.data(), *length)) : std::nullopt;
}

std::string written(float value) {
    ot3::control::NumberBuffer digits{};
    return std::string(ot3::write_json_number(value, digits));
}

float float_of(std::string_view text) {
    const auto number = ot3::read_json_number(text);
    REQUIRE(number.has_value());
    return number->value;
}

TEST_CASE("JSON numbers: whole or not") {
    CHECK(ot3::read_json_number("2")->whole);
    CHECK(ot3::read_json_number("-7")->integer == -7);
    CHECK(ot3::read_json_number("+7")->integer == 7);
    CHECK(ot3::read_json_number("9223372036854775807")->integer == 9223372036854775807);
    CHECK_FALSE(ot3::read_json_number("9223372036854775808")->whole);
    CHECK_FALSE(ot3::read_json_number("2.0")->whole);
    CHECK_FALSE(ot3::read_json_number("2e0")->whole);
}

TEST_CASE("JSON numbers: values as the original's library calculates them") {
    CHECK(float_of("9.9") == 9.900001F);  // not the nearest float, which is 9.9
    CHECK(float_of("35") == 35.0F);
    CHECK(float_of("-0.5") == -0.5F);
    CHECK(float_of("1.5e2") == 150.0F);
    CHECK(float_of("1.5E+2") == 150.0F);
    CHECK(float_of("1500e-1") == 150.0F);
    CHECK(float_of(".5") == 0.5F);
    CHECK(float_of("5.") == 5.0F);
    CHECK(float_of("8388607e5") == 0x1.869ffep39F);     // the last one in float: in double it ends in ffc
    CHECK(float_of("8388608e-11") == 0x1.5fd7fep-14F);  // the first one in double: in float it ends in d80
    CHECK(float_of("16777217.5") == 16777218.0F);       // too many digits for float: double
    CHECK(float_of("0.1000000000000000055511151231257827") == 0.1F);     // digits beyond the double are dropped
    CHECK(float_of("123456789012345678901234567890") == 1.2345679e29F);  // the same before the point
    CHECK(float_of("12345678901234567890.5") == 1.2345679e19F);
    CHECK(float_of("1e-40") == 1e-40F);
    CHECK(float_of("0e999999") == 0.0F);
    CHECK(float_of("1e-999999") == 0.0F);
    CHECK(std::isinf(float_of("1e39")));
    CHECK(std::isinf(float_of("1e999999")));
    CHECK(float_of("-1e999999") < 0.0F);
}

TEST_CASE("JSON numbers: many digits cannot overflow a counter") {
    CHECK(std::isinf(float_of(std::string(30000, '9'))));
    CHECK(float_of("0." + std::string(30000, '0') + "1") == 0.0F);
}

TEST_CASE("JSON numbers: other texts are none") {
    for (const char* text : {"", "-", "+", "e5", "1x", "1.5x", "nan", "inf", " 1", "--1", "0x10", "1e5.5"}) {
        CAPTURE(text);
        CHECK_FALSE(ot3::read_json_number(text).has_value());
    }
}

TEST_CASE("JSON numbers are written with the digits of the original") {
    CHECK(written(21.0F) == "21");
    CHECK(written(0.00833F) == "0.00833");
    CHECK(written(-1.2F) == "-1.2");
    CHECK(written(9.900001F) == "9.900001");
    CHECK(written(20.123457F) == "20.12346");
    CHECK(written(0.0012345678F) == "0.001235");
    CHECK(written(NAN) == "null");
    CHECK(written(INFINITY) == "null");
}

TEST_CASE("JSON numbers that have to stay the same") {
    const auto exactly = [](float value) {
        ot3::control::NumberBuffer digits{};
        return std::string(ot3::write_exact_json_number(value, digits));
    };
    CHECK(exactly(45.099998F) == "4.509999847e1");  // 45.1 is read as 45.100002
    CHECK(exactly(0.00833F) == "0.00833");
    CHECK(exactly(0.031F) == "3.099999949e-2");
    CHECK(exactly(20.123457F) == "2.012345695e1");
    CHECK(exactly(0.0012345678F) == "1.234567841e-3");
    CHECK(exactly(-INFINITY) == "null");
    // The reader does not reach every float: about one in 5000 comes back one or two steps beside it.
    std::size_t others = 0;
    std::size_t numbers = 0;
    for (std::uint32_t bits = 0; bits < 0x7F800000U; bits += 10'007) {
        const auto value = std::bit_cast<float>(bits);
        const std::string text = exactly(value);
        CAPTURE(text);
        const float read = ot3::read_json_number(text)->value;
        CHECK(std::nextafter(std::nextafter(value, read), read) == read);
        others += read == value ? 0 : 1;
        ++numbers;
    }
    CHECK(others < numbers / 4000);
}

TEST_CASE("JSON values of each type") {
    CHECK(read(" null").type == Type::Null);
    CHECK(ot3::flag_of(read("true")) == true);
    CHECK(ot3::flag_of(read("false")) == false);
    CHECK(ot3::whole_of(read("12")) == 12);
    CHECK(ot3::number_of(read("12.5")) == 12.5F);
    CHECK(read("\"a b\"").raw == "a b");
    CHECK(read(R"("a\"b")").raw == R"(a\"b)");
    CHECK(read("[1, [2]] x").raw == "[1, [2]]");
    CHECK(read(R"({"a":{"b":[]},"c":"}"})").type == Type::Object);
}

TEST_CASE("JSON values are not converted") {
    CHECK_FALSE(ot3::flag_of(read("1")).has_value());
    CHECK_FALSE(ot3::whole_of(read("\"1\"")).has_value());
    CHECK_FALSE(ot3::whole_of(read("1.0")).has_value());
    CHECK_FALSE(ot3::number_of(read("true")).has_value());
    CHECK_FALSE(ot3::number_of(read("1e39")).has_value());
    CHECK(std::isinf(*ot3::any_number_of(read("1e39"))));
    CHECK_FALSE(ot3::any_number_of(read("'1'")).has_value());
    std::array<char, 8> target{};
    CHECK_FALSE(ot3::decode_text(read("5"), target).has_value());
}

TEST_CASE("broken JSON values") {
    for (const char* text : {"",        "x",     "tru",        "\"open",     "\"open\\\"", "\"\\q\"",    "\"\\u12\"",
                             "'a\"",    "[1",    "[1,]",       "[1 2]",      "{\"a\"}",    "{\"a\":}",   "{a-b:1}",
                             "{:1}",    "{a:b}", "{\"a\":1",   "{\"a\":1,}", "[}",         "{\"a\":[1}", "[1,x]",
                             "[truex]", "[20x]", "{'a\\q':1}", "/**/1",      "NaN",        "True",       "None"}) {
        CAPTURE(text);
        CHECK_FALSE(ot3::is_json(text, AsTheOriginal));
    }
}

TEST_CASE("broken JSON: what was read before the break") {
    CHECK(ot3::flag_of(read("trx")) == true);
    CHECK(ot3::flag_of(read("f")) == false);
    CHECK(read("\"open").type == Type::Null);
    CHECK(read("+").type == Type::Null);
    CHECK(read("[1, 2 x").raw == "[1, 2 ");
    CHECK(read("[1, x").raw == "[1, x");
    CHECK(read("{'a':1").type == Type::Object);
    CHECK(ot3::find_member({R"({"a":1,"a":tr)", AsTheOriginal}, "a").raw == "true");
    CHECK(ot3::find_member({R"({"a":1,"a":x)", AsTheOriginal}, "a").type == Type::Null);
}

TEST_CASE("texts and names in single quotes, names without quotes") {
    CHECK(read("'a\"b'").raw == "a\"b");
    CHECK(read(R"('a\'b')").raw == R"(a\'b)");
    CHECK(ot3::find_member({"{'chMin':35}", AsTheOriginal}, "chMin").raw == "35");
    CHECK(ot3::find_member({"{chMin : 35}", AsTheOriginal}, "chMin").raw == "35");
    CHECK(ot3::find_member({"{0a_`Z:35}", AsTheOriginal}, "0a_`Z").raw == "35");
    CHECK(ot3::find_member({"{\"\":35}", AsTheOriginal}, "").raw == "35");
    CHECK(ot3::is_json(R"({'a':"b",c:[{d:'e'}]})", AsTheOriginal));
}

TEST_CASE("nesting up to the limit") {
    const std::size_t deepest = ot3::JsonCursor::kDeepest;
    CHECK(ot3::is_json(std::string(deepest, '[') + std::string(deepest, ']'), AsTheOriginal));
    CHECK_FALSE(ot3::is_json(std::string(deepest + 1, '[') + std::string(deepest + 1, ']'), AsTheOriginal));
}

TEST_CASE("one complete value, whatever follows it") {
    CHECK(ot3::is_json(" {\"a\" : [1 , 2.5, null, \"x\"] } \r\n", AsTheOriginal));
    CHECK(ot3::is_json("{} {}", AsTheOriginal));
    CHECK(ot3::is_json("{}}", AsTheOriginal));
    CHECK_FALSE(ot3::is_json("nonsense", AsTheOriginal));
    CHECK_FALSE(ot3::is_json("", AsTheOriginal));
}

TEST_CASE("members up to a break") {
    ot3::JsonMembers members(R"({"a":1, "b" : "x","c":)", AsTheOriginal);
    CHECK(members.next()->name == "a");
    CHECK(members.next()->value.raw == "x");
    CHECK(members.next()->value.type == Type::Null);
    CHECK_FALSE(members.next().has_value());
    for (const char* text : {"[]", "{}", "", "{\"a\" 1}", "{-:1}"}) {
        CAPTURE(text);
        CHECK_FALSE(ot3::JsonMembers(text, AsTheOriginal).next().has_value());
    }
}

TEST_CASE("items up to a break") {
    ot3::JsonItems items("[1, true, x]", AsTheOriginal);
    CHECK(items.next()->raw == "1");
    CHECK(items.next()->raw == "true");
    CHECK_FALSE(items.next().has_value());
    CHECK_FALSE(items.next().has_value());
    CHECK_FALSE(ot3::JsonItems("[]", AsTheOriginal).next().has_value());
    CHECK_FALSE(ot3::JsonItems("{}", AsTheOriginal).next().has_value());
}

TEST_CASE("find_member takes the last one of a name") {
    CHECK(ot3::find_member({R"({"a":1,"b":2,"a":3})", AsTheOriginal}, "a").raw == "3");
    CHECK(ot3::find_member({R"({"\u0061":4})", AsTheOriginal}, "a").raw == "4");
    CHECK(ot3::find_member({R"({"a":1})", AsTheOriginal}, "b").type == Type::Null);
    CHECK(ot3::find_member({R"({"a":1})", AsTheOriginal}, "b").raw == "null");
}

TEST_CASE("escapes in JSON texts") {
    CHECK(decoded(R"(a\"\\\/\b\f\n\r\tz)") == "a\"\\/\b\f\n\r\tz");
    CHECK(decoded(R"(\u0041\u00e4\u20AC)") == "A\u00e4\u20ac");
    CHECK(decoded(R"(\ud83d\ude00!)") == "\U0001F600!");
    CHECK(decoded("") == "");
}

TEST_CASE("half a surrogate pair, as the original reads it") {
    CHECK(decoded(R"(\ud83dx)") == "x");
    CHECK(decoded(R"(a\ud83d)") == "a");
    CHECK(decoded(R"(\ud83d\u0041)") == "A");
    CHECK(decoded(R"(\ud83d\ud83d\ude00)") == "\U0001F600");
    CHECK(decoded(R"(\ude00)") == "\xf0\x90\x88\x80");
    CHECK(decoded(R"(\ud7ff\ue000)") == "\xed\x9f\xbf\xee\x80\x80");
    CHECK(decoded(R"(\udfff\udc00)") == "\xf0\x90\x8f\xbf\xf0\x90\x80\x80");
}

TEST_CASE("a zero in a text is a character like any other") {
    CHECK(decoded(R"(a\u0000b)") == std::string("a\0b", 3));
    CHECK_FALSE(ot3::text_equals(R"(a\u0000)", "a"));
}

TEST_CASE("escapes that are none end the text") {
    for (const char* raw : {R"(\)", R"(\x)", R"(\u12)", R"(\u12g4)", R"(\u)", R"(\0)"}) {
        CAPTURE(raw);
        CHECK(ot3::written_length(raw) == 0);
        CHECK(decoded(raw) == "");
    }
    CHECK(ot3::written_length(std::string_view("\0", 1)) == 0);
    CHECK(ot3::written_length(R"(\')") == 2);
    CHECK(ot3::written_length("a") == 1);
}

TEST_CASE("which characters are written as escapes") {
    CHECK(ot3::escape_of('"') == R"(\")");
    CHECK(ot3::escape_of('\\') == R"(\\)");
    CHECK(ot3::escape_of('\b') == R"(\b)");
    CHECK(ot3::escape_of('\t') == R"(\t)");
    CHECK(ot3::escape_of('\0') == R"(\u0000)");
    CHECK(ot3::escape_of('/').empty());
    CHECK(ot3::escape_of('\x01').empty());
}

TEST_CASE("comparing texts") {
    CHECK(ot3::text_equals("chMin", "chMin"));
    CHECK(ot3::text_equals(R"(ch\u004din)", "chMin"));
    CHECK_FALSE(ot3::text_equals("chMin2", "chMin"));
    CHECK_FALSE(ot3::text_equals("chMi", "chMin"));
    CHECK(ot3::same_text(R"(ch\u004din)", "chMin"));
    CHECK_FALSE(ot3::same_text("chMin", "chMi"));
    CHECK_FALSE(ot3::same_text("chMi", "chMin"));
    CHECK_FALSE(ot3::same_text("chMin", "chMax"));
}

TEST_CASE("a text or value that is too long is refused, not cut") {
    std::array<char, 3> target{};
    CHECK(ot3::decode_text({.type = Type::Text, .raw = "abc"}, target) == 3);
    CHECK_FALSE(ot3::decode_text({.type = Type::Text, .raw = "abcd"}, target).has_value());
}

}  // namespace
