#include "weather_part.h"

#include "ot3/update/update_lock.h"

namespace ot3::network {

void WeatherPart::pass(bool has_network) {
    const bool may_ask = has_network && unit_.update_lock().holder() == update::LockHolder::Nobody;
    // A job of the main loop itself runs at once.
    static_cast<void>(unit_.in_main_loop([&](MainLoop& main) { work(main, may_ask); }));
}

void WeatherPart::work(MainLoop& main, bool may_ask) {
    if (is_sending_ && !may_ask) {
        sender_.cancel();
    }
    if (is_sending_ && sender_.has_ended()) {
        is_sending_ = false;
        client_.take(main.now_ms(), transfer_.outcome(), main.sensors());
    }
    const std::optional<weather::Request> request = client_.next_request(main.now_ms(), main.settings(), may_ask);
    if (!request.has_value()) {
        return;
    }
    transfer_.begin(main.now_ms(), *request);
    sender_.send(transfer_);
    is_sending_ = true;
}

}  // namespace ot3::network
