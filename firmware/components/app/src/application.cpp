#include "application.h"

#include <driver/gpio.h>
#include <esp_app_desc.h>
#include <esp_err.h>
#include <esp_intr_alloc.h>
#include <esp_log.h>
#include <esp_system.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <array>
#include <string_view>

#include "hang_for_test.h"
#include "ot3/app/application.h"
#include "ot3/board/require.h"
#include "ot3/board/time.h"
#include "ot3/deviations.h"
#include "ot3/difference_store.h"
#include "ot3/elapsed.h"
#include "ot3/our_entries.h"
#include "ot3/stm_frame.h"
#include "reserved_memory.h"
#include "restart_reason.h"
#include "settings_mapping.h"

namespace ot3::app {
namespace {

constexpr TaskPlan kInterruptSetup{.name = "gpio-isr-init", .priority = 24, .core = 1};
constexpr TaskPlan kDisplaySetup{.name = "Display Setup", .priority = 20, .core = tskNO_AFFINITY};
constexpr TaskPlan kBoilerSetup{.name = "OT Init", .priority = 22, .core = 1};
constexpr UBaseType_t kRadioStartPriority = 1;  // as in ESP-IDF's examples, which start the radio in the main task
constexpr TaskPlan kSmartHome{.name = "ha-mqtt", .priority = 1, .core = tskNO_AFFINITY};

// Stacks of the first three (specs/05a, section 4)
constexpr std::uint32_t kInterruptSetupStack = 3072;
constexpr std::uint32_t kLongestInterruptSetupMs = 5'000;
constexpr std::uint32_t kDisplaySetupStack = 8192;
constexpr std::uint32_t kBoilerSetupStack = 6144;

constexpr const char* kTag = "start";
constexpr std::uint32_t kReadyPollMs = 10;
constexpr std::uint32_t kSlowPassMs = 150;  // is logged
constexpr std::uint32_t kPauseWithWorkMs = 1;
constexpr std::uint32_t kPauseWithoutWorkMs = 20;
constexpr std::uint32_t kPauseBetweenPassesMs = 50;

[[noreturn]] void run_smart_home(void* network) {
    constexpr std::uint32_t kPeriodMs = 250;
    watchdog::join();
    while (true) {
        watchdog::report();
        static_cast<network::Network*>(network)->serve_smart_home();
        board::wait_ms(kPeriodMs);
    }
}

Application& application(const Variant& variant) {
    static Application instance(variant);
    return instance;
}

}  // namespace

Application::Application(const Variant& variant)
    : settings_(reserved::settings(), reserved::storage_text()),
      plan_(settings_.values(), settings_.places(), reserved::storage_text()),
      builtin_sensor_(i2c_),
      stm_({.wrap_safe_timers = firmware_deviations().wrap_safe_timers}),
      boiler_(stm_, boiler_part_),
      chip_restart_(variant.chip_restart),
      screen_actions_(settings_, plan_, network_, bluetooth_, restart_),
      display_(i2c_, stm_, screen_actions_, reserved::drawing_buffer(), reserved::pages(), variant.screen),
      room_(variant.room),
      unit_({
          .settings = &settings_,
          .room = &room_,
          .screen = &screen_actions_,
          .restart = &restart_,
          .display = &display_,
          .stm = &stm_,
          .boiler = &boiler_part_,
          .plan = &plan_,
          .update = &update_,
          .network = &network_,
          .bluetooth = &bluetooth_,
      }),
      console_(unit_.main_loop(), network_, settings_) {}

void Application::start() {
    settings_.start_flash();
    update_.check_start();
    // Nothing else watches this task. A new version that hangs from here on is restarted and has not passed its trial.
    watchdog::start();
    watchdog::join();
    start_interrupt_service();
    console_.start();
    start_display();
    log_version_and_memory();
    settings_.load();
    if (update_.is_first_start_back() && settings_.ours_are_stored()) {
        forget_schedule_and_hold(settings_.ours());  // older than what the vendor's version has done (decision 66)
    }
    settings_loaded_ = true;
    time_.start(time_settings(settings_.values()));
    if (!update_.is_reduced()) {
        time_.connect();
    }
    watchdog::report();
    update_.start_watching();
    control::restore_difference(room_.sensors().sensor_difference(), settings_.ours());
    capabilities_ = settings_.capabilities();
    boiler_part_.start(board::now_ms(), capabilities_, learned_values(settings_.values()));
    BoilerInput first = boiler_input(settings_.values());
    first.orders = first_orders(control_settings_for(settings_.values(), update_.is_reduced()));
    boiler_part_.tell(first);
    start_boiler();
    watchdog::report();
    unit_.open();
    if (update_.is_reduced()) {
        start_link_first();
    } else {
        network_.start(unit_, network::Extent::Full, update_.routes());
        note_restart();
        start_task(kSmartHome, reserved::smart_home_task(), run_smart_home, &network_);
        stm_.start();
    }
    power_.start(may_sleep(settings_.values()));
    plan_.start();
    wait_until_ready();
}

/// In a reduced start (decision 68), because the start of the network may be what hangs.
void Application::start_link_first() {
    note_restart();
    stm_.start();
    if (!update_.leaves_out_network()) {
        time_.connect();
        network_.start(unit_, network::Extent::Reduced, update_.routes());
        start_task(kSmartHome, reserved::smart_home_task(), run_smart_home, &network_);
    }
}

void Application::note_restart() {
    const esp_reset_reason_t reason = esp_reset_reason();
    ESP_LOGI(kTag, "reason of the last restart: %d", static_cast<int>(reason));
    restart_reason::read(reason);
    boiler_part_.start_keeping_integral(restart_reason::for_control(reason));
}

/// In a task on core 1, because the interrupts of the pins shall be served there.
void Application::start_interrupt_service() {
    board::require(start_short_task(
        kInterruptSetup, kInterruptSetupStack,
        [](void* self) {
            // Without ESP_INTR_FLAG_IRAM, because what StmLink does in the interrupt is not in internal memory. If the
            // cache is ever off, the interrupt waits, as that of the UART does; its 128 bytes last for 11 ms, then
            // bytes are lost, and the boiler is asked again.
            board::require(gpio_install_isr_service(ESP_INTR_FLAG_LEVEL3));
            static_cast<Application*>(self)->interrupts_ready_ = true;
            vTaskDelete(nullptr);
        },
        this));
    const std::uint32_t start_ms = board::now_ms();  // the watchdog does not run yet
    while (!interrupts_ready_) {
        board::require(elapsed_ms(board::now_ms(), start_ms) < kLongestInterruptSetupMs ? ESP_OK : ESP_ERR_TIMEOUT);
        board::wait_ms(1);
    }
}

void Application::start_display() {
    const esp_err_t started = start_short_task(
        kDisplaySetup, kDisplaySetupStack,
        [](void* self) {
            auto& app = *static_cast<Application*>(self);
            hang_for_test();
            display::Display::reset_panel();
            const bool works = app.display_.start_hardware();
            while (!app.settings_loaded_) {
                board::wait_ms(kReadyPollMs);  // normally loaded long ago; nothing changes them during the start
            }
            if (works) {
                const display::LightSettings light = light_settings(app.settings_.values());
                app.display_.light_up(light);
                const std::uint32_t start_ms = board::now_ms();
                app.display_.start_pages(app.view({}));  // the main loop is starting the network just now
                ESP_LOGI(kTag, "pages built in %lu ms on core %d",
                         static_cast<unsigned long>(elapsed_ms(board::now_ms(), start_ms)),
                         static_cast<int>(xPortGetCoreID()));
                app.display_.light_up(light);
            }
            app.display_ready_ = true;
            vTaskDelete(nullptr);
        },
        this, core_for_test(kDisplaySetup.core));
    if (started != ESP_OK) {
        ESP_LOGE(kTag, "no memory to start the display: it stays dark until the next start, the heating works");
        display_ready_ = true;  // without pages; everything else runs
    }
}

/// The radio last, unlike the original (decision 0009): heating must not depend on it, and its start has no time limit.
/// Before it the task steps back behind the task `OT` on the same core, in case the start asks the radio for ever
/// without a pause.
void Application::start_boiler() {
    board::require(start_short_task(
        kBoilerSetup, kBoilerSetupStack,
        [](void* self) {
            auto& app = *static_cast<Application*>(self);
            app.bluetooth_.set_up();
            app.boiler_.set_up();
            vTaskPrioritySet(nullptr, kRadioStartPriority);
            if (!app.update_.is_reduced()) {
                app.bluetooth_.start_radio();
            }
            vTaskDelete(nullptr);
        },
        this));
}

void Application::wait_until_ready() {
    while (!display_ready_ || !boiler_.is_ready()) {
        board::wait_ms(kReadyPollMs);
    }
}

void Application::pass() {
    const std::uint32_t now_ms = board::now_ms();
    serve_stm(now_ms);
    watch_stm(now_ms);
    watchdog::report();
    update_.note_password(settings_.values().get<settings::Id::WebAuthEn>() &&
                          !settings_.values().get<settings::Id::WebAuthHash>().empty());
    update_.pass(
        {
            .now_ms = now_ms,
            .boiler = boiler_part_.state(),
            .network = network_.status(),
            .orders = room_.sensors().orders(),
            .is_stored = settings_.is_stored(),
        },
        restart_);
    restart_if_due(now_ms);
    network_.pass();
    network_.serve_web();
    console_.pass(now_ms);
    unit_.work();
    builtin_sensor_.work(now_ms);
    run_room(now_ms);
    update_.save_unless_busy([&] {
        const control::Orders& orders = room_.sensors().orders();
        plan_.pass({
            .now_ms = now_ms,
            .unix_s = TimeService::unix_time_s(),
            .room_c = orders.room.raw_c,
            .room_known = orders.room.valid,
            .on_fallback = orders.room_fallback.active,
            .is_corrected = orders.room_fallback.is_corrected,
            .outside_c = orders.outside_c,
        });
        settings_.save_if_due(now_ms);
        unit_.save_burner_mark(now_ms);
    });
    power_.follow(may_sleep(settings_.values()));
    display::LightSettings light = light_settings(settings_.values());
    light.previews_dimmed = screen_actions_.previews_dimmed();
    screen::View& shown = view(network_.status());
    screen_actions_.show_next_point(shown);
    const bool lit = display_.pass(shown, light);
    unit_.publish({.uptime_s = board::uptime_s(), .orders = room_.sensors().orders(), .display_is_on = lit});
    if (const std::uint32_t took_ms = elapsed_ms(board::now_ms(), now_ms); took_ms > kSlowPassMs) {
        ESP_LOGW(kTag, "a pass of the main loop took %lu ms", static_cast<unsigned long>(took_ms));
    }
    board::wait_ms(lit ? kPauseWithWorkMs : kPauseWithoutWorkMs);
}

void Application::restart_if_due(std::uint32_t now_ms) {
    if (!restart_.is_due(now_ms) || network_.status().keeping == network::Status::Keeping::Storing ||
        !update_.prepare_restart()) {
        return;
    }
    if (const auto lines = RestartRequest::keep_updates_away(stm_)) {
        // With this text the vendor's version would begin a download. No version of ours needs it (F11, B.2.4).
        static_cast<void>(settings_.values().set(settings::Id::OtaMark, std::string_view()));
        settings_.save_now();
        if (update_.removes_extras()) {
            settings_.remove_ours();
        }
        esp_restart();
    }
}

void Application::serve_stm(std::uint32_t now_ms) {
    if (!stm_was_asked_) {
        stm_was_asked_ = stm_.send(link::encode_status_request().bytes());
    }
    constexpr std::size_t kMostBytesAtOnce = 64;
    std::array<std::uint8_t, kMostBytesAtOnce> buffer{};
    for (auto bytes = stm_.receive(buffer); !bytes.empty(); bytes = stm_.receive(buffer)) {
        for (const std::uint8_t byte : bytes) {
            if (const auto answer = room_.take_byte(now_ms, byte)) {
                boiler_.hand_over(now_ms, *answer);
                chip_restart_.on_answer(*answer);
            }
        }
    }
}

/// Only with a switch on: a pulse for an STM32 that seems to hang.
// EMPTY("The second chip, which talks to the boiler"): nobody is told about a pulse. That is needed before a
// switch goes on.
void Application::watch_stm(std::uint32_t now_ms) {
    if (!chip_restart_.is_on()) {
        return;
    }
    const auto words_sent = static_cast<std::uint32_t>(boiler_part_.state().statistics.sent);
    chip_restart_.pass({.now_ms = now_ms, .words_sent = words_sent, .updating = update_.is_busy()}, stm_);
}

/// Takes over changed settings, reads the sensors and gives the control its orders.
void Application::run_room(std::uint32_t now_ms) {
    const BoilerState boiler = boiler_part_.state();
    if (boiler.capabilities != capabilities_) {
        update_.save_unless_busy([&] {
            capabilities_ = boiler.capabilities;
            settings_.set_capabilities(capabilities_);
        });
    }
    change_log_.hybrid_state(boiler.hybrid);
    if (!update_.is_reduced()) {  // then nothing of burner protection runs (decision 68)
        burner_log_.pass(boiler_part_, burner_report_);
    }
    const settings::Notice notice = learned_settings_.pass(settings_, boiler_part_);
    if (notice.time_service) {
        time_.change(time_settings(settings_.values()));
    }
    change_log_.missing_weather_entries(settings_.values());
    const control::ControlSettings wanted = control_settings_for(settings_.values(), update_.is_reduced());
    bluetooth_.pass(now_ms, wanted.sensors.room_source, settings_.values().get<settings::Id::BleSensorAddr>());
    const control::SourceReadings readings{
        .ble = bluetooth_.reading(now_ms),
        .boiler = boiler.outside,
        .early_start = plan_.starts_early(),
    };
    BoilerInput input = boiler_input(settings_.values());
    input.orders = room_.sensors().run(now_ms, wanted, notice.any, readings, builtin_sensor_);
    input.time = TimeService::now();
    input.unix_time_s = TimeService::unix_time_s();
    input.network = !network_.status().station_address.empty();
    boiler_part_.tell(input);
    update_.save_unless_busy([&] {
        if (!control::store_difference(room_.sensors().sensor_difference(), settings_.ours(), now_ms)) {
            ESP_LOGW(kTag, "the difference of the room sensors could not be saved");
        }
    });
}

std::string_view Application::trouble(const network::Status& network) {
    const control::Orders& orders = room_.sensors().orders();
    const OwnTroubleSigns ours = {
        .without_network = update_.leaves_out_network(),
        .reduced_after_crashes = update_.is_reduced(),
        .builtin_stands_in = false,  // comes from the orders
        .storage_failed = !settings_.is_stored() || plan_.not_stored().any(),
    };
    shown_trouble_ = screen_trouble(boiler_part_.state(), orders, network, ours, board::now_ms());
    return shown_trouble_.text();
}

/// In a frame of its own, so that nothing of it is on the stack while LVGL draws.
[[gnu::noinline]] screen::View& Application::view(const network::Status& network) {
    screen::View& view = reserved::shown_view();
    view = screen_view(settings_.values(), room_.sensors().orders(), network);
    show_boiler(view, settings_.values(), boiler_part_.state(), board::now_ms());
    bluetooth_.show(view);
    view.pause = shown_pause(burner_report_);
    screen_actions_.show_schedule(view);
    view.system.firmware_version = std::data(esp_app_get_description()->version);
    view.system.uptime_s = board::uptime_s();
    view.system.trouble = trouble(network);
    view.system.local_time = TimeService::text(local_time_);
    return view;
}

void run_application(const Variant& variant) {
    Application& app = application(variant);
    app.start();
    log_version_and_memory();
    while (true) {
        app.pass();
        board::wait_ms(kPauseBetweenPassesMs);
    }
}

}  // namespace ot3::app
