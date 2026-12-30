#include "portal_requests.h"

#include <array>
#include <optional>

#include "ot3/json_reader.h"

namespace ot3::network {

namespace {

/// False if the value is a text that is too long. Every other type counts as an empty text.
template <std::size_t kLongest>
bool take_text(const JsonValue& value, ShortText<kLongest>& target) {
    if (value.type != JsonValue::Type::Text) {
        return true;
    }
    std::array<char, kLongest> characters{};
    const std::optional<std::size_t> length = decode_text(value, characters);
    if (!length.has_value()) {
        return false;
    }
    target.add(std::string_view(characters.data(), *length));
    return true;
}

std::string_view text_of(ConnectionState::Step step) {
    switch (step) {
        case ConnectionState::Step::Connecting:
            return "connecting";
        case ConnectionState::Step::Connected:
            return "connected";
        case ConnectionState::Step::Failed:
            return "failed";
        case ConnectionState::Step::Idle:
            break;
    }
    return "idle";
}

}  // namespace

CredentialsRequest read_credentials(std::string_view body) {
    CredentialsRequest request;
    const JsonBody sent{body, JsonReading::SlipsAllowed};
    if (body.empty()) {
        request.complaint = "empty body";
    } else if (body.size() > kLongestCredentialsBody) {
        request.complaint = "body too large";
    } else if (json_break(sent).has_value()) {
        request.complaint = "the request is incomplete";
    } else if (!take_text(find_member(sent, "ssid"), request.credentials.name)) {
        request.complaint = "the network name is too long";
    } else if (!take_text(find_member(sent, "password"), request.credentials.password)) {
        request.complaint = "the password is too long";
    } else if (request.credentials.name.view().empty()) {
        request.complaint = "missing ssid";
    }
    return request;
}

void write_credentials_answer(JsonPrinter& json, std::string_view complaint) {
    json.open_object();
    json.flag("success", complaint.empty());
    if (!complaint.empty()) {
        json.text("error", complaint);
    }
    json.close_object();
}

void write_networks(JsonPrinter& json, std::span<const SeenNetwork> networks) {
    json.open_list();
    for (const SeenNetwork& network : networks) {
        json.open_object();
        json.text("ssid", network.name.view());
        json.whole("rssi", network.signal_dbm);
        json.whole("auth", network.security);
        json.close_object();
    }
    json.close_list();
}

void write_connection_state(JsonPrinter& json, const ConnectionState& state) {
    json.open_object();
    json.text("state", text_of(state.step));
    if (!state.address.empty()) {
        json.text("ip", state.address);
    }
    constexpr std::size_t kLongestHost = 64;
    ShortText<kLongestHost> host;
    json.text("host", host.add(state.host_name).add(".local").view());
    if (!state.reason.empty()) {
        json.text("reason", state.reason);
    }
    if (!state.storage_works) {
        json.text("nvsStatus", "FAILED");  // as in /system-status; the original has nothing here
    }
    if (!state.is_kept) {  // the same
        json.open_list("notSaved");
        json.text("wifi");
        json.close_list();
    }
    json.close_object();
}

}  // namespace ot3::network
