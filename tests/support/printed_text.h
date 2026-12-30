#pragma once

#include <doctest/doctest.h>
#include <unistd.h>

#include <array>
#include <cstddef>
#include <cstdio>
#include <string>

namespace ot3::test {

/// Everything that is written to the standard output, where the log of the simulation goes, all levels.
class PrintedText {
public:
    PrintedText() : file_(std::tmpfile()), output_(dup(STDOUT_FILENO)) {
        REQUIRE(file_ != nullptr);
        REQUIRE(std::fflush(stdout) == 0);
        REQUIRE(dup2(fileno(file_), STDOUT_FILENO) >= 0);
    }
    PrintedText(const PrintedText&) = delete;
    PrintedText(PrintedText&&) = delete;
    PrintedText& operator=(const PrintedText&) = delete;
    PrintedText& operator=(PrintedText&&) = delete;
    ~PrintedText() { static_cast<void>(end()); }

    /// The text, once. After that the output is the usual one again.
    std::string end() {
        std::string text;
        if (file_ == nullptr) {
            return text;
        }
        static_cast<void>(std::fflush(stdout));
        static_cast<void>(dup2(output_, STDOUT_FILENO));
        close(output_);
        std::rewind(file_);
        std::array<char, 4096> part{};
        for (std::size_t size = 0; (size = std::fread(part.data(), 1, part.size(), file_)) > 0;) {
            text.append(part.data(), size);
        }
        static_cast<void>(std::fclose(file_));
        file_ = nullptr;
        return text;
    }

private:
    std::FILE* file_;
    int output_;
};

}  // namespace ot3::test
