#pragma once

#include <string_view>

#include "ot3/update/request_rules.h"

// NOLINTNEXTLINE(readability-identifier-naming): httpd_req_t of ESP-IDF's web server
struct httpd_req;

namespace ot3::network {

/// An address that another part of the firmware answers by itself, for example because it takes a whole file. It comes
/// before the server's own table. In the open set-up network it does not exist, as everything but the set-up page.
struct ExtraRoute {
    /// In the task of the web server, after the sign-in; the body has not been read. The texts in `head` are only valid
    /// until the handler returns. False: the connection has to be closed.
    using Handler = bool (*)(httpd_req* raw, const update::RequestHead& head, void* context);

    bool is_post = false;
    std::string_view path;
    Handler handler = nullptr;
    void* context = nullptr;  ///< for the handler
};

}  // namespace ot3::network
