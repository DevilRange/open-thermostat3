#pragma once

#include <cstddef>
#include <optional>
#include <span>
#include <string_view>

#include "http.h"
#include "ot3/network/unit.h"
#include "wifi_part.h"

namespace ot3::network {

/// What the unit answers in its own open network (spec 05a, 8.2): the requests of the set-up page and those with which
/// phones and computers find out whether there is internet. Nothing else can be reached there, because anybody nearby
/// may enter. Belongs to the task of the web server.
class Portal {
public:
    /// `buffer`: for the text of one answer.
    Portal(Unit& unit, WifiPart& wifi, std::span<char> buffer) : unit_(unit), wifi_(wifi), buffer_(buffer) {}

    Portal(const Portal&) = delete;
    Portal(Portal&&) = delete;
    Portal& operator=(const Portal&) = delete;
    Portal& operator=(Portal&&) = delete;
    ~Portal() = default;

    /// True for the set-up page and what belongs to it: find_file() has them.
    [[nodiscard]] static bool is_file(const Request& request);
    /// The answer if the body is too long to be read.
    [[nodiscard]] std::optional<Answer> refuse_early(const Request& headers, std::size_t body_length) const;
    [[nodiscard]] static bool reads_body(const Request& headers);
    /// Nothing: a search is still running; to be asked again after a short pause. That ends after at most 8 s.
    [[nodiscard]] std::optional<Answer> answer(const Request& request);

private:
    [[nodiscard]] std::optional<Answer> search();
    [[nodiscard]] Answer configure(std::string_view body);
    [[nodiscard]] Answer status();
    [[nodiscard]] Answer finish();
    [[nodiscard]] Answer lead_to_page(std::string_view path) const;
    [[nodiscard]] Answer credentials_answer(std::string_view complaint) const;

    Unit& unit_;
    WifiPart& wifi_;
    std::span<char> buffer_;
    bool is_searching_ = false;
};

}  // namespace ot3::network
