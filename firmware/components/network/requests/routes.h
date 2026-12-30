#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

#include "http.h"
#include "ot3/json_reader.h"
#include "ot3/network/readings.h"
#include "ot3/network/unit.h"
#include "ot3/settings_config.h"
#include "ot3/settings_refusal.h"
#include "web_deviations.h"

namespace ot3::network {

/// A request while the main loop carries it out.
struct Job {
    const Request* request;
    MainLoop* main;
    const Readings* readings;
    std::span<char> buffer;  ///< for the text of the answer
    const WebDeviations* fixes;
    std::string_view new_password;  ///< the hash of the password that the request brings; empty: none
};

/// Who may use an address while the login is on.
enum class Access : std::uint8_t { Free, SignedIn, SignedInOrBearer };

struct Route {
    using Handler = Answer (*)(const Job& job);

    Method method = Method::Get;
    std::string_view path;
    Handler handler = nullptr;  ///< runs in the main loop; none: the task of the web server answers alone
    Access access = Access::SignedIn;
    bool needs_json_type = false;  ///< refused without `Content-Type: application/json`, against forms of other sites
    update::LockHolder lock = update::LockHolder::Nobody;  ///< must not meet an update (F08, section 4)
};

/// For the test that goes through all of them.
[[nodiscard]] std::span<const Route> all_routes();
/// The address, or nothing if there is none for this method.
[[nodiscard]] const Route* find_route(Method method, std::string_view path);

// The handlers that change settings.
[[nodiscard]] Answer save_config(const Job& job);
[[nodiscard]] Answer save_sensor_config(const Job& job);
[[nodiscard]] Answer save_schedule(const Job& job);
[[nodiscard]] Answer save_member_id(const Job& job);
[[nodiscard]] Answer save_max_modulation(const Job& job);
[[nodiscard]] Answer restore_backup(const Job& job);
[[nodiscard]] Answer reset_settings(const Job& job);
/// `/extras-seen`, ours: the user keeps or resets the settings in `backInUse`.
[[nodiscard]] Answer answer_own_settings(const Job& job);

// Values from outside.
[[nodiscard]] Answer set_values(const Job& job);
[[nodiscard]] Answer set_integral(const Job& job);

[[nodiscard]] Answer hold(const Job& job);
[[nodiscard]] Answer act_on_hybrid(const Job& job);
[[nodiscard]] Answer start_scan(const Job& job);

// The unit itself.
[[nodiscard]] Answer download_backup(const Job& job);
[[nodiscard]] Answer update_progress(const Job& job);
[[nodiscard]] Answer restart(const Job& job);
[[nodiscard]] Answer reset_wifi(const Job& job);

/// The answer of `/fw-upload-stm`. The original says "File uploaded successfully" whatever has happened.
[[nodiscard]] Answer answer_to(StmUpdate result);

/// The answer to a request that was not carried out because of what it contains.
[[nodiscard]] Answer refused(const WebDeviations& fixes, std::string_view text);
/// The body and how it is read: as the settings read the same kind of request.
[[nodiscard]] JsonBody body_of(const Job& job, JsonReading allowed);
/// The answer to a body that is not complete JSON, with the place of the break. Nothing if it can be read.
[[nodiscard]] std::optional<Answer> refuse_broken(const Job& job, const JsonBody& body);
/// The answer after a function of the settings. `allowed`: what that function has read the body with.
[[nodiscard]] Answer answer_to(const Job& job, settings::Refusal refusal,
                               JsonReading allowed = JsonReading::SlipsAllowed);

inline constexpr std::string_view kAnswerTooLong = "The answer is too long";

}  // namespace ot3::network
