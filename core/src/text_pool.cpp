#include "ot3/text_pool.h"

#include <algorithm>
#include <iterator>
#include <numeric>

namespace ot3::settings {

std::size_t TextPool::start_of(std::size_t index) const {
    const auto before = std::span(lengths_).first(index);
    return std::accumulate(before.begin(), before.end(), std::size_t{0});
}

std::string_view TextPool::get(std::size_t index) const {
    const auto text = std::span(characters_).subspan(start_of(index), std::span(lengths_)[index]);
    return {text.data(), text.size()};
}

std::span<char> TextPool::spare() {
    return std::span(characters_).subspan(start_of(kTexts));
}

void TextPool::take_spare(std::size_t index, std::size_t length) {
    const auto place_at = [this](std::size_t offset) {
        return std::next(characters_.begin(), static_cast<std::ptrdiff_t>(offset));
    };
    const std::size_t start = start_of(index);
    const std::size_t end = start_of(kTexts);
    std::uint16_t& stored_length = std::span<std::uint16_t>(lengths_)[index];
    // The new text moves before the old one, everything else back by its length; then the gap of the old one closes.
    std::rotate(place_at(start), place_at(end), place_at(end + length));
    std::copy(place_at(start + length + stored_length), place_at(end + length), place_at(start + length));
    stored_length = static_cast<std::uint16_t>(length);
}

}  // namespace ot3::settings
