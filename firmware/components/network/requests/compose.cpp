#include "compose.h"

#include <algorithm>
#include <cstddef>

#include "cut.h"

namespace ot3::network {

std::string_view compose(std::span<char> target, std::initializer_list<std::string_view> pieces) {
    std::size_t length = 0;
    for (const std::string_view piece : pieces) {
        const std::span<char> free = target.subspan(length);
        const std::string_view fitting = front_of(piece, free.size());
        std::ranges::copy(fitting, free.begin());
        length += fitting.size();
    }
    return {target.data(), length};
}

}  // namespace ot3::network
