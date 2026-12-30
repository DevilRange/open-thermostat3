#pragma once

#include <atomic>

#include "ot3/board/pinned.h"
#include "ot3/update/request_rules.h"
#include "ot3/update_device/orders.h"

// NOLINTNEXTLINE(readability-identifier-naming): httpd_req_t of ESP-IDF's web server
struct httpd_req;

namespace ot3::update {

/// The requests of an update (F08, section 9), for the task of the web server. It has checked the session before and
/// has not read the body. All of them return false if the connection has to be closed.
class WebRequests : private board::Pinned {
public:
    explicit WebRequests(Orders& updater) : updater_(updater) {}

    /// From the main loop: the page asks for a password before an update if there is one.
    void note_password(bool is_set) { has_password_ = is_set; }

    [[nodiscard]] bool upload(httpd_req* raw, const RequestHead& head);    ///< POST /fw-upload
    [[nodiscard]] bool progress(httpd_req* raw, const RequestHead& head);  ///< GET /ota-progress
    [[nodiscard]] bool state(httpd_req* raw, const RequestHead& head);     ///< GET /ota-state
    [[nodiscard]] bool go_back(httpd_req* raw, const RequestHead& head);   ///< POST /ota-back
    [[nodiscard]] bool close(httpd_req* raw, const RequestHead& head);     ///< POST /ota-seen

private:
    Orders& updater_;
    std::atomic<bool> has_password_ = false;
};

}  // namespace ot3::update
