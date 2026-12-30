// A line of the log while a file comes in. ESP-IDF's httpd_sock_err() writes one before it looks at `errno`, which
// tells a silence from a lost connection. In an image without a console the write fails and has a reason of its own.
#include <doctest/doctest.h>
#include <esp_log.h>
#include <unistd.h>

#include <cerrno>
#include <cstdarg>
#include <cstdio>
#include <string>

#include "ot3/board/console_port.h"

namespace {

vprintf_like_t& log_function() {
    static vprintf_like_t function = nullptr;
    return function;
}

/// Neither input nor output, until the end of the block.
class NoConsole {
public:
    NoConsole() {
        (void)std::fflush(stdout);
        (void)::close(STDIN_FILENO);
        (void)::close(STDOUT_FILENO);
    }
    ~NoConsole() {
        (void)::dup2(input_, STDIN_FILENO);
        (void)::dup2(output_, STDOUT_FILENO);
        (void)::close(input_);
        (void)::close(output_);
        std::clearerr(stdout);
    }
    NoConsole(const NoConsole&) = delete;
    NoConsole& operator=(const NoConsole&) = delete;
    NoConsole(NoConsole&&) = delete;
    NoConsole& operator=(NoConsole&&) = delete;

private:
    int input_ = ::dup(STDIN_FILENO);
    int output_ = ::dup(STDOUT_FILENO);
};

}  // namespace

vprintf_like_t esp_log_set_vprintf(vprintf_like_t function) {
    const vprintf_like_t before = log_function();
    log_function() = function;
    return before;
}

TEST_CASE("a log line that cannot be written leaves the reason why nothing came from the browser") {
    const std::string line(100'000, 'x');  // longer than any buffer of the output, so that it is really written
    std::va_list values{};                 // the line has no place for one
    int written = 0;
    int reason = 0;
    bool can_read = true;
    const std::uint32_t lines = ot3::board::ConsolePort::log_lines();
    {
        const NoConsole no_console;
        can_read = ot3::board::ConsolePort::start();
        errno = EAGAIN;
        written = log_function()(line.c_str(), values);
        reason = errno;
    }
    CHECK_FALSE(can_read);
    CHECK(written < 0);
    CHECK(reason == EAGAIN);
    CHECK(ot3::board::ConsolePort::log_lines() == lines + 1);
}
