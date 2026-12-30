#include "update_part.h"

#include <esp_attr.h>
#include <esp_log.h>

#include <optional>

#include "own_area.h"
#include "reserved_memory.h"
#include "task.h"

namespace ot3::app {
namespace {

constexpr TaskPlan kUpdate{.name = "OTA", .priority = 5, .core = tskNO_AFFINITY};

[[nodiscard]] update::Health health_of(const Surroundings& around) {
    const BoilerState& boiler = around.boiler;
    const network::Status& network = around.network;
    const control::Orders& orders = around.orders;
    const control::RoomState& room = orders.room;
    const bool is_boiler_answering = shown_connection(boiler, around.now_ms) != link::Connection::None;
    const bool is_room_missing = room.failed || orders.room_fallback.active;
    return {
        .control_passes = boiler.passes,
        .is_storage_working = around.is_stored,
        .has_stm32_answered = boiler.stm32_has_answered,
        .has_network = !network.stored_name.has_value() || !network.stored_name->empty(),
        .is_connected = !network.station_address.empty(),
        .is_hotspot_up = !network.setup_address.empty(),
        .is_web_answering = false,  // the updater asks the web server itself
        .answering = {.boiler = is_boiler_answering, .room = room.valid && !is_room_missing},
        .missing = {.boiler = !is_boiler_answering, .room = is_room_missing},
    };
}

using Requests = update::WebRequests;

template <bool (Requests::*kRequest)(httpd_req*, const update::RequestHead&)>
bool answer(httpd_req* raw, const update::RequestHead& head, void* requests) {
    return (static_cast<Requests*>(requests)->*kRequest)(raw, head);
}

}  // namespace

UpdatePart::Plain& UpdatePart::make_plain(update::WebRequests& requests) {
    EXT_RAM_BSS_ATTR static std::optional<Plain> memory;
    return memory.emplace(std::to_array<network::ExtraRoute>({
        {.is_post = true, .path = "/fw-upload", .handler = answer<&Requests::upload>, .context = &requests},
        {.is_post = false, .path = "/ota-progress", .handler = answer<&Requests::progress>, .context = &requests},
        {.is_post = false, .path = "/ota-state", .handler = answer<&Requests::state>, .context = &requests},
        {.is_post = true, .path = "/ota-back", .handler = answer<&Requests::go_back>, .context = &requests},
        {.is_post = true, .path = "/ota-seen", .handler = answer<&Requests::close>, .context = &requests},
    }));
}

UpdatePart::UpdatePart()
    : plain_(make_plain(requests_)),
      updater_(plain_.storage, reserved::update_file(), start_task),
      requests_(updater_) {}

void UpdatePart::check_start() {
    if (!plain_.storage.open("ot3-update", own_area::kPartition)) {
        ESP_LOGE("update", "no storage: updates from a file are refused");
    }
    updater_.check_start();
}

bool UpdatePart::start_task(update::Updater& updater, std::uint32_t stack_bytes) {
    return start_short_task(
               kUpdate, stack_bytes,
               [](void* self) {
                   static_cast<update::Updater*>(self)->run();
                   vTaskDelete(nullptr);
               },
               &updater) == ESP_OK;
}

void UpdatePart::pass(const Surroundings& around, RestartRequest& restart) {
    updater_.tell(health_of(around));
    if (updater_.needs_restart() && !has_asked_for_restart_) {
        has_asked_for_restart_ = true;
        restart.ask(around.now_ms, update::Updater::kPauseBeforeRestartMs);
    }
    if (updater_.is_try_due() && !has_asked_for_try_) {
        has_asked_for_try_ = true;
        ESP_LOGW("update", "the reduced start ends: restart with everything");
        restart.ask(around.now_ms, 0);
    }
}

std::uint32_t UpdatePart::reduced_minutes_left() const {
    constexpr std::uint32_t kMinuteMs = 60'000;
    return (updater_.reduced_ms_left() + kMinuteMs - 1) / kMinuteMs;
}

}  // namespace ot3::app
