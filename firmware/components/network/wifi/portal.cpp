#include "portal.h"

#include "json_printer.h"
#include "page_files.h"
#include "portal_requests.h"
#include "routes.h"

namespace ot3::network {

namespace {

constexpr std::string_view kScan = "/api/scan";
constexpr std::string_view kConfigure = "/api/configure";
constexpr std::string_view kStatus = "/api/status";
constexpr std::string_view kDone = "/api/done";
constexpr std::uint32_t kRetryS = 10;
constexpr Answer kNoSearch{.status = kUnavailable, .type = ContentType::Json, .text = "[]"};

Answer json_answer(const JsonPrinter& json) {
    const std::optional<std::string_view> text = json.result();
    return text.has_value() ? Answer{.type = ContentType::Json, .text = *text}
                            : Answer{.status = kServerError, .text = kAnswerTooLong};
}

}  // namespace

bool Portal::is_file(const Request& request) {
    return request.method == Method::Get && request.path != "/login" &&
           (request.path == "/" || is_free_page(request.path));
}

bool Portal::reads_body(const Request& headers) {
    return headers.method == Method::Post && headers.path == kConfigure;
}

std::optional<Answer> Portal::refuse_early(const Request& headers, std::size_t body_length) const {
    if (reads_body(headers) && body_length > kLongestCredentialsBody) {
        return credentials_answer("body too large");
    }
    return std::nullopt;
}

std::optional<Answer> Portal::answer(const Request& request) {
    if (request.method == Method::Post) {
        if (request.path == kConfigure) {
            return configure(request.body);
        }
        return request.path == kDone ? finish() : Answer{.status = kNotFound, .text = "Not found"};
    }
    if (request.path == kScan) {
        return search();
    }
    return request.path == kStatus ? status() : lead_to_page(request.path);
}

std::optional<Answer> Portal::search() {
    std::optional<Answer> answer;
    const bool done = unit_.in_main_loop([this, &answer](MainLoop& main) {
        Wifi& wifi = wifi_.wifi();
        if (!is_searching_ && !wifi.start_search(main.now_ms())) {
            answer = kNoSearch;
            return;
        }
        is_searching_ = wifi.search() == Wifi::Search::Running;
        if (is_searching_) {
            return;
        }
        JsonPrinter json(buffer_);
        write_networks(json, wifi.found());
        answer = wifi.search() == Wifi::Search::Done ? json_answer(json) : kNoSearch;
    });
    if (!done) {
        is_searching_ = false;
        return kNoSearch;
    }
    return answer;
}

Answer Portal::credentials_answer(std::string_view complaint) const {
    JsonPrinter json(buffer_);
    write_credentials_answer(json, complaint);
    return json_answer(json);
}

Answer Portal::configure(std::string_view body) {
    const CredentialsRequest wanted = read_credentials(body);
    if (!wanted.complaint.empty()) {
        return credentials_answer(wanted.complaint);
    }
    const bool done = unit_.in_main_loop(
        [this, &wanted](MainLoop& main) { wifi_.wifi().try_network(wanted.credentials, main.now_ms()); });
    return credentials_answer(done ? "" : "the thermostat is busy, try again");
}

Answer Portal::status() {
    JsonPrinter json(buffer_);
    const bool done = unit_.in_main_loop([this, &json](MainLoop& /*main*/) {
        const Wifi& wifi = wifi_.wifi();
        write_connection_state(json,
                               {
                                   .step = wifi.step(),
                                   .address = wifi.step() == ConnectionState::Step::Connected ? wifi_.address() : "",
                                   .host_name = wifi_.names().host.view(),
                                   .reason = wifi.step() == ConnectionState::Step::Failed ? wifi.failure() : "",
                                   .storage_works = unit_.storage() == Storage::Works,
                                   .is_kept = wifi.keeping() != Wifi::Keeping::Failed,
                               });
    });
    return done ? json_answer(json) : Answer{.status = kUnavailable, .text = "The thermostat is busy"};
}

Answer Portal::finish() {
    const bool done = unit_.in_main_loop([this](MainLoop& main) { wifi_.wifi().end_portal(main.now_ms()); });
    return credentials_answer(done ? "" : "the thermostat is busy, try again");
}

/// Phones and computers ask for a page of their maker to see whether there is internet. Led to the set-up page, they
/// show it by themselves. After the connection they are told to ask again: the network will be gone then.
Answer Portal::lead_to_page(std::string_view path) const {
    if (path == "/connecttest.txt") {
        return {.text = "Microsoft NCSI"};  // the original does not lead Windows to the page either
    }
    bool is_connected = false;
    static_cast<void>(unit_.in_main_loop([this, &is_connected](MainLoop& /*main*/) {
        is_connected = wifi_.wifi().step() == ConnectionState::Step::Connected;
    }));
    if (is_connected && path != "/generate_204") {
        return {.status = kUnavailable, .text = "", .retry_after_s = kRetryS};
    }
    return {.status = kFound, .text = "", .to_setup_page = true};
}

}  // namespace ot3::network
