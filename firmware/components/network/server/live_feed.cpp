#include "live_feed.h"

#include <algorithm>
#include <optional>

#include "json_printer.h"
#include "live_message.h"

namespace ot3::network {

void LiveFeed::update(MainLoop& main) {
    const settings::Settings& settings = main.settings();
    if (!schedule_.is_due(main.now_ms(), settings.revision())) {
        return;
    }
    memory_.readings = {};
    main.read(memory_.readings);
    JsonPrinter json(memory_.draft);
    json.open_object();
    write_live_state(json, settings, memory_.readings);
    json.close_object();
    const std::string_view text = json.result().value_or("{}");  // never too long; the texts in it have limits
    const LoginRule rule = network::login_rule(settings, fixes_);
    {
        const board::Lock::Use use = lock_.take();
        rule_ = rule;
        std::ranges::copy(text, memory_.state.begin());
        state_length_ = text.size();
    }
    has_news_.store(true);
}

LoginRule LiveFeed::login_rule() const {
    const board::Lock::Use use = lock_.take();
    return rule_;
}

std::string_view LiveFeed::fetch(std::span<char, kLongestState> target) {
    has_news_.store(false);  // first, so that a newer state is never missed
    const board::Lock::Use use = lock_.take();
    std::ranges::copy(memory_.state, target.begin());
    return {target.data(), state_length_};
}

}  // namespace ot3::network
