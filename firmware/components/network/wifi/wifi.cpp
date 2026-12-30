#include "wifi.h"

#include <algorithm>

#include "ot3/elapsed.h"

namespace ot3::network {

namespace {

constexpr std::uint32_t kQuietMs = 30'000;      // without an event the driver has forgotten us (B151)
constexpr std::uint32_t kNoAddressMs = 60'000;  // a slow router is not to be disturbed
constexpr std::uint32_t kLeaveMs = 2000;        // only if the driver never tells that the unit has left
constexpr std::uint32_t kLongestSearchMs = 8000;
constexpr std::uint32_t kLongestTryMs = 55'000;  // the page asks for a little more than 60 s
constexpr std::uint32_t kPortalStaysMs = 20'000;
constexpr std::uint32_t kLastAnswerMs = 1000;             // for the answer to the page that ends the portal
constexpr std::uint32_t kPortalStaysUnsavedMs = 300'000;  // time to save again
constexpr unsigned kStoreTries = 5;
constexpr std::uint32_t kStorePauseMs = 200;  // a driver that is not ready must not use up the tries

// Reasons of ESP-IDF, esp_wifi_types_generic.h.
constexpr std::uint8_t kOwnLeaving = 8;
constexpr std::uint8_t kNotFound = 201;
constexpr std::array<std::uint8_t, 4> kWrongPassword = {14, 15, 202, 204};

/// Another attempt with the same data would end the same way. After any other reason ESP-IDF's own portal tries again,
/// and so did the original.
bool is_final(std::uint8_t reason) {
    return reason == kNotFound || std::ranges::find(kWrongPassword, reason) != kWrongPassword.end();
}

/// Decision 61: fewer reasons than above, because nobody waits for this answer, and it must be right.
WifiTrouble trouble_of(std::uint8_t reason) {
    constexpr std::uint8_t kHandshakeTooLong = 15;
    constexpr std::uint8_t kHandshakeTimeout = 204;
    if (reason == kHandshakeTooLong || reason == kHandshakeTimeout) {
        return WifiTrouble::CheckPassword;
    }
    return reason == kNotFound ? WifiTrouble::NotFound : WifiTrouble::None;
}

/// Decision 49.
std::string_view failure_text(std::uint8_t reason) {
    return reason == kNotFound ? "Network not found" : "Incorrect password";
}

}  // namespace

void Wifi::start(std::uint32_t now_ms) {
    network_ = radio_.stored();
    is_portal_open_ = !network_.has_value() || network_->name.view().empty();
    last_ms_ = now_ms;
    static_cast<void>(radio_.start(is_portal_open_));  // pass() repeats it as long as there is no event
}

bool Wifi::wants_connection() const {
    if (is_portal_open_) {
        return step_ == ConnectionState::Step::Connecting || step_ == ConnectionState::Step::Connected;
    }
    return network_.has_value() && !network_->name.view().empty();
}

void Wifi::take(const RadioEvent& event, std::uint32_t now_ms) {
    last_ms_ = now_ms;
    switch (event.kind) {
        case RadioEvent::Kind::Started:
            is_started_ = true;
            go_on(now_ms);
            break;
        case RadioEvent::Kind::Linked:
            take_link(now_ms);
            break;
        case RadioEvent::Kind::LinkLost:
            take_loss(event.reason, now_ms);
            break;
        case RadioEvent::Kind::Addressed:
            // Not a late one of the network before: it would pass for a proof of the next one.
            if (!is_leaving_ && (link_ == Link::Linked || link_ == Link::Up)) {
                take_address(event.address, now_ms);
            }
            break;
        case RadioEvent::Kind::AddressLost:
            link_ = link_ == Link::Up ? Link::Linked : link_;
            break;
        case RadioEvent::Kind::SearchEnded:
            take_search(event.worked);
            go_on(now_ms);
            break;
    }
}

void Wifi::note_end(WifiTrouble end) {
    end_before_ = last_end_;
    last_end_ = end;
}

/// The driver can still be busy with the network before when it is asked for the next one, and refuse. What it joins
/// then is not what the user wants.
void Wifi::take_link(std::uint32_t now_ms) {
    if (is_leaving_) {
        return;
    }
    if (is_asked_) {
        link_ = Link::Linked;
        last_end_ = end_before_ = WifiTrouble::None;  // the network is there and the password is right
    } else {
        leave(now_ms);
    }
}

void Wifi::take_loss(std::uint8_t reason, std::uint32_t now_ms) {
    const bool was_attempt = link_ != Link::Up;
    link_ = Link::Down;
    const bool was_wanted = is_leaving_;
    is_leaving_ = false;
    if (!was_wanted && was_attempt) {
        note_end(trouble_of(reason));
    }
    // The event of our own leaving can be late, during the attempt with the next network. It says nothing about that.
    const bool is_own = was_wanted || reason == kOwnLeaving;
    if (!is_own && is_portal_open_ && step_ == ConnectionState::Step::Connecting) {
        failure_ = failure_text(reason);
        if (is_final(reason)) {
            give_up(failure_, now_ms);
        }
    }
    go_on(now_ms);
}

void Wifi::take_address(const Ipv4& address, std::uint32_t now_ms) {
    link_ = Link::Up;
    address_ = address;
    last_end_ = end_before_ = WifiTrouble::None;
    if (is_portal_open_ && step_ == ConnectionState::Step::Connecting) {
        failure_ = {};
        begin_to_store(now_ms);  // "Connected" comes when it is known whether it will last
    }
}

void Wifi::take_search(bool worked) {
    search_ = worked ? Search::Done : Search::None;
    if (worked) {
        const auto seen = std::span(found_).first(std::min(radio_.take_found(found_), found_.size()));
        const auto hidden =
            std::ranges::remove_if(seen, [](const SeenNetwork& one) { return one.name.view().empty(); });
        found_count_ = seen.size() - hidden.size();
    }
}

void Wifi::pass(std::uint32_t now_ms) {
    while (const std::optional<RadioEvent> event = radio_.next_event()) {
        take(*event, now_ms);
    }
    if (is_leaving_ && has_elapsed(now_ms, leaving_ms_, kLeaveMs)) {
        is_leaving_ = false;
        link_ = Link::Down;
        go_on(now_ms);
    }
    if (search_ == Search::Running && !search_waits_ && has_elapsed(now_ms, search_ms_, kLongestSearchMs)) {
        take_search(false);
        go_on(now_ms);
    }
    if (keeping_ == Keeping::Storing && has_elapsed(now_ms, store_ms_, kStorePauseMs)) {
        store(now_ms);
        go_on(now_ms);
    }
    if (is_portal_open_) {
        watch_portal(now_ms);
    }
    if (has_elapsed(now_ms, last_ms_, link_ == Link::Linked ? kNoAddressMs : kQuietMs)) {
        take_silence(now_ms);
    }
}

void Wifi::take_silence(std::uint32_t now_ms) {
    if (!is_started_) {
        last_ms_ = now_ms;
        is_started_ = radio_.start(is_portal_open_);  // if it has started, only the event is missing
        go_on(now_ms);
    } else if (wants_connection() && !is_leaving_ && search_ != Search::Running) {
        if (link_ == Link::Up && radio_.is_connected()) {
            last_ms_ = now_ms;
        } else if (link_ == Link::Down) {
            connect(now_ms);
        } else {
            note_end(WifiTrouble::None);
            leave(now_ms);
        }
    }
}

void Wifi::go_on(std::uint32_t now_ms) {
    if (is_leaving_ || link_ != Link::Down) {
        return;
    }
    if (keeping_ == Keeping::Storing && store_tries_ == 0) {
        store(now_ms);
    }
    if (!is_started_ || keeping_ == Keeping::Storing) {
        return;
    }
    if (search_waits_) {
        search_waits_ = false;
        search_ms_ = now_ms;
        search_ = radio_.search() ? Search::Running : Search::None;
    }
    if (search_ != Search::Running && wants_connection()) {
        connect(now_ms);
    }
}

void Wifi::choose(const WifiCredentials& network) {
    network_ = network;
    is_asked_ = false;
}

void Wifi::connect(std::uint32_t now_ms) {
    if (!network_.has_value()) {
        return;
    }
    last_ms_ = now_ms;
    const Radio::Attempt attempt = radio_.connect(*network_);
    if (attempt == Radio::Attempt::Begun) {
        link_ = Link::Trying;
        is_asked_ = true;
    } else if (attempt == Radio::Attempt::Unusable && is_portal_open_) {
        give_up(failure_text(0), now_ms);
    }
}

void Wifi::leave(std::uint32_t now_ms) {
    is_leaving_ = true;
    leaving_ms_ = now_ms;
    last_ms_ = now_ms;
    radio_.disconnect();
}

void Wifi::begin_to_store(std::uint32_t now_ms) {
    keeping_ = Keeping::Storing;
    store_tries_ = 0;
    store(now_ms);
}

/// Nothing is left to be stored. A network that was still waiting for it is lost, and whoever entered it on the screen
/// has to hear that.
void Wifi::drop_storing() {
    keeping_ = keeping_ == Keeping::Storing ? Keeping::Failed : Keeping::Stored;
}

/// Not during an attempt and not while the unit is leaving: the driver might refuse, and that says nothing about the
/// storage.
void Wifi::store(std::uint32_t now_ms) {
    if (!network_.has_value() || is_leaving_ || link_ == Link::Trying) {
        return;
    }
    ++store_tries_;
    store_ms_ = now_ms;
    if (radio_.store(*network_)) {
        keeping_ = Keeping::Stored;
    } else if (store_tries_ >= kStoreTries) {
        keeping_ = Keeping::Failed;  // as without a storage (B144): the network works until the next restart
    }
    if (keeping_ != Keeping::Storing && link_ == Link::Up && step_ == ConnectionState::Step::Connecting) {
        step_ = ConnectionState::Step::Connected;
        step_ms_ = now_ms;
    }
}

bool Wifi::start_search(std::uint32_t now_ms) {
    if (search_ == Search::Running) {
        return true;
    }
    if (!is_started_ || (is_portal_open_ && step_ == ConnectionState::Step::Connecting)) {
        return false;
    }
    if (link_ == Link::Trying || is_leaving_) {
        search_ = Search::Running;
        search_waits_ = true;
        if (!is_leaving_) {
            leave(now_ms);
        }
        return true;
    }
    search_ms_ = now_ms;
    search_ = radio_.search() ? Search::Running : Search::None;
    return search_ == Search::Running;
}

void Wifi::try_network(const WifiCredentials& wanted, std::uint32_t now_ms) {
    const bool is_connected = link_ == Link::Up && !is_leaving_ && network_.has_value() &&
                              network_->name.view() == wanted.name.view() &&
                              network_->password.view() == wanted.password.view();
    choose(wanted);
    step_ = ConnectionState::Step::Connecting;
    step_ms_ = now_ms;
    failure_ = {};
    end_ms_.reset();
    if (is_connected && keeping_ == Keeping::Failed) {
        begin_to_store(now_ms);
        return;
    }
    drop_storing();  // nothing to store before there is an address
    if (link_ != Link::Down && !is_leaving_) {
        leave(now_ms);
    }
    go_on(now_ms);
}

void Wifi::give_up(std::string_view reason, std::uint32_t now_ms) {
    step_ = ConnectionState::Step::Failed;
    failure_ = reason;
    choose({});
    drop_storing();  // what the storage has stays there
    if (link_ != Link::Down) {
        leave(now_ms);
    }
}

void Wifi::end_portal(std::uint32_t now_ms) {
    if (step_ == ConnectionState::Step::Connected && !end_ms_.has_value()) {
        end_ms_ = now_ms;
    }
}

void Wifi::watch_portal(std::uint32_t now_ms) {
    if (step_ == ConnectionState::Step::Connecting && has_elapsed(now_ms, step_ms_, kLongestTryMs)) {
        give_up(failure_, now_ms);
    }
    const bool is_done = end_ms_.has_value() && has_elapsed(now_ms, *end_ms_, kLastAnswerMs);
    const std::uint32_t stays_ms = keeping_ == Keeping::Failed ? kPortalStaysUnsavedMs : kPortalStaysMs;
    if (step_ == ConnectionState::Step::Connected && (is_done || has_elapsed(now_ms, step_ms_, stays_ms))) {
        is_portal_open_ = false;
        step_ = ConnectionState::Step::Idle;
        radio_.close_setup_network();
    }
}

void Wifi::replace_network(const WifiCredentials& wanted, std::uint32_t now_ms) {
    choose(wanted);
    last_end_ = end_before_ = WifiTrouble::None;
    if (link_ != Link::Down && !is_leaving_) {
        leave(now_ms);
    }
    begin_to_store(now_ms);
    go_on(now_ms);
}

void Wifi::forget_network(std::uint32_t now_ms) {
    choose({});
    last_end_ = end_before_ = WifiTrouble::None;
    keeping_ = Keeping::Stored;
    radio_.forget();
    if (link_ != Link::Down && !is_leaving_) {
        leave(now_ms);
    }
}

}  // namespace ot3::network
