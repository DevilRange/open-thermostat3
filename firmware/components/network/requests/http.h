#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

/// Requests and answers as the pages and other programs see them (spec 03c). Without ESP-IDF, so that the PC can test
/// all of it.
namespace ot3::network {

enum class Method : std::uint8_t { Get, Post };

/// A request that has arrived completely. The texts live until the answer has been sent. A header that is missing is
/// empty.
struct Request {
    Method method = Method::Get;
    std::string_view path;  ///< without what follows a "?"
    std::string_view accept;
    std::string_view authorization;
    std::string_view content_type;
    std::string_view cookie;
    std::string_view body;
};

enum class ContentType : std::uint8_t { Text, Json };

inline constexpr std::uint16_t kOk = 200;
inline constexpr std::uint16_t kFound = 302;
inline constexpr std::uint16_t kBadRequest = 400;
inline constexpr std::uint16_t kUnauthorized = 401;
inline constexpr std::uint16_t kForbidden = 403;
inline constexpr std::uint16_t kNotFound = 404;
inline constexpr std::uint16_t kTimeout = 408;
inline constexpr std::uint16_t kConflict = 409;
inline constexpr std::uint16_t kLengthRequired = 411;
inline constexpr std::uint16_t kUnsupportedMediaType = 415;
inline constexpr std::uint16_t kTooManyRequests = 429;
inline constexpr std::uint16_t kServerError = 500;
inline constexpr std::uint16_t kUnavailable = 503;

/// 32 hexadecimal digits, the content of the cookie `otsess`.
inline constexpr std::size_t kSessionLength = 32;
using SessionText = std::array<char, kSessionLength>;

/// What happens to the cookie of the browser.
enum class CookieChange : std::uint8_t { None, Set, Clear };

struct Answer {
    std::uint16_t status = kOk;
    ContentType type = ContentType::Text;
    std::string_view text = "OK";  ///< a constant, or it stands in the buffer that was given for the answer
    bool to_login_page = false;    ///< `Location: /login`
    bool to_setup_page = false;    ///< `Location: http://192.168.4.1/`
    CookieChange cookie = CookieChange::None;
    SessionText session{};            ///< for CookieChange::Set
    std::uint32_t retry_after_s = 0;  ///< `Retry-After`, if it is not 0
    std::uint32_t wait_ms = 0;        ///< to be waited before the answer is sent
};

}  // namespace ot3::network
