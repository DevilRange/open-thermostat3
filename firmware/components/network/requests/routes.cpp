#include "routes.h"

#include <algorithm>
#include <array>

#include "json_printer.h"
#include "state_answers.h"

namespace ot3::network {

namespace {

using update::LockHolder;

using StateWriter = void (*)(JsonPrinter& json, const Settings& settings, const Readings& readings);

template <StateWriter kWrite>
Answer read_state(const Job& job) {
    JsonPrinter json(job.buffer);
    json.open_object();
    kWrite(json, job.main->settings(), *job.readings);
    json.close_object();
    const std::optional<std::string_view> text = json.result();
    if (!text.has_value()) {
        return {.status = kServerError, .text = kAnswerTooLong};
    }
    return {.type = ContentType::Json, .text = *text};
}

constexpr auto kRoutes = std::to_array<Route>({
    {Method::Get, "/config-state", read_state<write_config_state>},
    {Method::Get, "/schedule-state", read_state<write_schedule_state>},
    {Method::Get, "/sensor-config-state", read_state<write_sensor_config_state>},
    {Method::Get, "/system-status", read_state<write_system_status>},
    {Method::Get, "/system-data", read_state<write_system_data>},
    {Method::Get, "/config-thermostat-state", read_state<write_thermostat_state>},
    {Method::Get, "/wifi-state", read_state<write_wifi_state>},
    {Method::Get, "/algo-state", read_state<write_hybrid_state>},
    {Method::Get, "/last-scan-results", read_state<write_scan_results>},
    {Method::Get, "/burner-protection", read_state<write_burner_protection>},
    {Method::Get, "/download-config", download_backup},
    {Method::Get, "/ota-progress", update_progress},
    {Method::Post, "/save-config", save_config},
    {Method::Post, "/save-sensor-config", save_sensor_config},
    {Method::Post, "/extras-seen", answer_own_settings, Access::SignedIn, true},
    {Method::Post, "/save-schedule", save_schedule},
    {Method::Post, "/save-member-id", save_member_id},
    {Method::Post, "/save-max-mod-level", save_max_modulation},
    {Method::Post, "/upload-config", restore_backup, Access::SignedIn, false, LockHolder::Backup},
    {Method::Post, "/reset-config", reset_settings, Access::SignedIn, true, LockHolder::Reset},
    {Method::Post, "/api/set", set_values, Access::SignedInOrBearer},
    {Method::Post, "/pid-ierr", set_integral},
    {Method::Post, "/hold", hold},
    {Method::Post, "/algo-action", act_on_hybrid},
    {Method::Post, "/start-scan", start_scan},
    {Method::Post, "/restart", restart, Access::SignedIn, true},
    {Method::Post, "/reset-wifi", reset_wifi, Access::SignedIn, true, LockHolder::Reset},
    {Method::Post, "/login", nullptr, Access::Free},
    {Method::Post, "/logout", nullptr, Access::Free},
});

}  // namespace

std::span<const Route> all_routes() {
    return kRoutes;
}

const Route* find_route(Method method, std::string_view path) {
    const auto* const route = std::ranges::find_if(
        kRoutes, [method, path](const Route& known) { return known.method == method && known.path == path; });
    return route == kRoutes.end() ? nullptr : route;
}

}  // namespace ot3::network
