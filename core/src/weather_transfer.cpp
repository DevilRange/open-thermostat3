#include "ot3/weather_transfer.h"

#include <string_view>

#include "ot3/elapsed.h"

namespace ot3::weather {

void Transfer::begin(std::uint32_t now_ms, const Request& wanted) {
    request_ = wanted;
    outcome_ = {};
    size_ = 0;
    began_ms_ = now_ms;
    stopped_by_.reset();
}

bool Transfer::take(std::uint32_t now_ms, std::span<const char> piece) {
    if (stopped_by_.has_value()) {
        return false;
    }
    if (has_elapsed(now_ms, began_ms_, kLongestMs)) {
        stopped_by_ = Failure::TooSlow;
    } else if (piece.size() > body_.size() - size_) {
        stopped_by_ = Failure::TooLarge;
    } else {
        for (const char character : piece) {
            body_.at(size_) = character;
            ++size_;
        }
    }
    return !stopped_by_.has_value();
}

void Transfer::finish(std::uint32_t now_ms, std::optional<int> status) {
    if (!status.has_value() && !stopped_by_.has_value()) {
        stopped_by_ = has_elapsed(now_ms, began_ms_, kLongestMs) ? Failure::TooSlow : Failure::NotReached;
    }
    outcome_ = stopped_by_.has_value()
                   ? Outcome{.temperatures = std::nullopt, .failure = *stopped_by_}
                   : read_answer(request_.service(), status.value_or(0), std::string_view(body_.data(), size_));
}

}  // namespace ot3::weather
