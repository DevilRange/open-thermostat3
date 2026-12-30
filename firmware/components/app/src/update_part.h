#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <span>

#include "boiler_part.h"
#include "nvs_storage.h"
#include "ot3/network/extra_route.h"
#include "ot3/network/network.h"
#include "ot3/orders.h"
#include "ot3/update_device/updater.h"
#include "ot3/update_device/web_requests.h"
#include "restart_request.h"

namespace ot3::app {

/// How the unit is doing, for the trial of a new version and for the notice after an update.
struct Surroundings {
    std::uint32_t now_ms;
    BoilerState boiler;
    std::reference_wrapper<const network::Status> network;
    std::reference_wrapper<const control::Orders> orders;
    bool is_stored;  ///< the settings are open
};

/// The update from a file and the trial of a new version (docs/features/F08-update-from-file.md) in the application.
class UpdatePart {
public:
    UpdatePart();

    /// As soon as the flash is ready and before all other parts, because they could crash. Goes back to the version
    /// before this one and does not return, if this one has not proved itself.
    void check_start();
    /// Starts the task `OTA` if this version is on trial. Needs the watchdog.
    void start_watching() { updater_.start_watching(); }

    /// In every pass. Asks for the restart after an update, and for the one at the end of a reduced start.
    void pass(const Surroundings& around, RestartRequest& restart);
    /// Before a restart: false as long as an update runs, and until a trial has ended. Try again in the next pass.
    [[nodiscard]] bool prepare_restart() { return updater_.prepare_restart(); }
    /// Calls `save`, unless the flash is needed for an update now: then what is due stays due. For everything that the
    /// main loop stores by itself. What the user asks for is stored at once; ESP-IDF's check is repeated anyway.
    template <typename Save>
    void save_unless_busy(const Save& save) {
        if (updater_.try_begin_saving()) {
            save();
            updater_.end_saving();
        }
    }

    /// For every task: settings may act again that the vendor's version did not know, until the user has answered.
    [[nodiscard]] bool was_away() const { return updater_.was_away(); }
    void note_away_answered() { updater_.note_away_answered(); }
    /// True only in the first start after the vendor's version may have run, from check_start() on.
    [[nodiscard]] bool is_first_start_back() const { return updater_.is_first_start_back(); }

    /// This start leaves out Bluetooth, MQTT and weather, because this version has crashed again and again (design
    /// decision 68). Known from check_start() on, the same until the restart.
    [[nodiscard]] bool is_reduced() const { return updater_.is_reduced(); }
    /// The same without the network too, because a start with it has crashed early as well.
    [[nodiscard]] bool leaves_out_network() const { return updater_.leaves_out_network(); }
    /// Until everything is tried again, rounded up. 0 in a full start.
    [[nodiscard]] std::uint32_t reduced_minutes_left() const;

    /// True shortly before the restart into the vendor's version, if no settings of ours are to stay.
    [[nodiscard]] bool removes_extras() const { return updater_.removes_extras(); }
    [[nodiscard]] update::UpdateLock& lock() { return updater_.lock(); }
    /// The program of this thermostat or that of the STM32 is being replaced, or something else needs the flash alone.
    [[nodiscard]] bool is_busy() { return lock().holder() != update::LockHolder::Nobody; }

    /// The addresses of the update for the web server. They live as long as this object.
    [[nodiscard]] std::span<const network::ExtraRoute> routes() const { return plain_.routes; }
    /// In every pass, for the page: whether a password protects the update.
    void note_password(bool is_set) { requests_.note_password(is_set); }

private:
    static constexpr std::size_t kRoutes = 5;
    /// In the PSRAM, because the internal memory is short. Only code of tasks uses it.
    struct Plain {
        std::array<network::ExtraRoute, kRoutes> routes;
        NvsStorage storage{std::span<char>{}};  ///< writes no texts
    };
    [[nodiscard]] static Plain& make_plain(update::WebRequests& requests);
    [[nodiscard]] static bool start_task(update::Updater& updater, std::uint32_t stack_bytes);

    Plain& plain_;
    update::Updater updater_;
    update::WebRequests requests_;
    bool has_asked_for_restart_ = false;
    bool has_asked_for_try_ = false;
};

}  // namespace ot3::app
