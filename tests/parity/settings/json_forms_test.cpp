#include <doctest/doctest.h>

#include <array>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>

#include "ot3/json_reader.h"
#include "ot3/json_text.h"
#include "ot3/settings_checks.h"
#include "ot3/settings_config.h"
#include "request_bench.h"

namespace {

using namespace ot3::settings;
using ot3::test::Answer;
using ot3::test::check_changes;
using ot3::test::kAsTheOriginal;
using ot3::test::send;
using enum ot3::JsonReading;

/// Resolves the escapes of characters that are not ASCII, which the reader of the tests does not know, with the reader
/// of the core. An escaped backslash stays, so that a body with \u in it reaches the core as it was sent.
std::string with_plain_characters(std::string_view text) {
    constexpr std::size_t kEscape = 6;  // \u00e4
    std::string result;
    while (!text.empty()) {
        const bool pair = text.starts_with("\\ud") && text[3] >= '8' && text[3] < 'c';
        const bool plain = !text.starts_with("\\u") || (text.starts_with("\\u00") && text[4] < '8');
        const std::size_t length = plain ? (text.front() == '\\' ? 2 : 1) : (pair ? 2 * kEscape : kEscape);
        const std::string_view written = text.substr(0, length);
        if (plain) {
            result += written;
        } else {
            ot3::JsonCharacters characters(written);
            while (const auto character = characters.next()) {
                result += *character;
            }
        }
        text.remove_prefix(length);
    }
    return result;
}

const ot3::json::Value& vectors() {
    static const ot3::json::Value kVectors = [] {
        std::ifstream file(std::string(OT3_VECTOR_DIR) + "/03-json-forms.json", std::ios::binary);
        const std::string text{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
        return ot3::json::parse(with_plain_characters(text));
    }();
    return kVectors;
}

TEST_CASE("json_forms: what the reader takes and where it ends") {
    REQUIRE(vectors()["json_forms"].size() == 83);
    for (const auto& run : vectors()["json_forms"].items()) {
        const std::string& body = run["body"].text();
        CAPTURE(run["note"].text());
        CAPTURE(body);
        REQUIRE(body.size() == run["body_length"].integer<std::size_t>());
        Settings settings;
        Settings expected;
        const Answer answer = send(settings, run["url"].text(), body, &run["changes"]);
        CHECK(run["status"].text() == std::to_string(answer.status) + " OK");
        CHECK(answer.text == run["text"].text());
        check_changes(settings, 0, expected, run["changes"]);
    }
}

TEST_CASE("json_forms_mqtt_config: the MQTT command takes the same") {
    REQUIRE(vectors()["json_forms_mqtt_config"].size() == 4);
    for (const auto& run : vectors()["json_forms_mqtt_config"].items()) {
        CAPTURE(run[0].text());
        Settings settings;
        Settings expected;
        (void)save_config(settings, run[1].text(), kAsTheOriginal);
        check_changes(settings, 0, expected, run[2]);
    }
}

TEST_CASE("web_password_bytes: what is hashed, and whether the login is on") {
    const std::string hash(kPasswordHashLength, 'a');
    std::size_t passwords = 0;
    for (const auto& row : vectors()["web_password_bytes"].items()) {
        if (row[1].type() != ot3::json::Value::Type::Bool) {
            continue;  // the names of the columns
        }
        const std::string body = R"({"webAuthPass":")" + row[0].text() + R"(","webAuthEn":true})";
        CAPTURE(body);
        Settings settings;
        const ConfigOutcome outcome = save_config(settings, body, kAsTheOriginal);
        CHECK_FALSE(settings.get<Id::WebAuthEn>());  // the hash comes first
        const bool hashed = row[2].type() == ot3::json::Value::Type::String;
        REQUIRE(outcome.new_password.has_value() == hashed);
        if (hashed) {
            std::array<char, 16> password{};
            const auto length = ot3::decode_text(*outcome.new_password, password);
            REQUIRE(length.has_value());
            const std::vector<std::uint8_t> expected = ot3::test::bytes_of(row[2].text());
            CHECK(std::string(password.data(), *length) == std::string(expected.begin(), expected.end()));
            REQUIRE(store_password_hash(settings, outcome, hash));
        }
        CHECK(settings.get<Id::WebAuthEn>() == ot3::test::flag_of(row[1]));
        ++passwords;
    }
    CHECK(passwords == 13);
}

TEST_CASE("name_without_quotes: all 256 bytes") {
    REQUIRE(vectors()["name_without_quotes"]["inside"].text() == "0-9 A-Z _ ` a-z");
    const std::string allowed = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ_`abcdefghijklmnopqrstuvwxyz";
    for (int byte = 0; byte < 256; ++byte) {
        const char character = static_cast<char>(byte);
        const bool taken = allowed.find(character) != std::string::npos;
        const bool blank = std::string_view(" \t\r\n").find(character) != std::string_view::npos;
        CAPTURE(byte);
        const std::string inside = std::string("{a") + character + "b:1}";
        CHECK(ot3::is_json(inside, AsTheOriginal) == taken);
        const std::string first = std::string("{") + character + "b:1}";
        CHECK(ot3::is_json(first, AsTheOriginal) == (taken || blank || character == '}'));  // {} is complete
    }
}

}  // namespace
