#include "panel.h"

#include <algorithm>
#include <array>
#include <functional>

namespace ot3::screen_test {
namespace {

void visit_shown(const lv_obj_t* object, const lv_obj_class_t& kind,
                 const std::function<void(const lv_obj_t*)>& visit) {
    if (lv_obj_has_flag(object, LV_OBJ_FLAG_HIDDEN)) {
        return;
    }
    if (lv_obj_check_type(object, &kind)) {
        visit(object);
    }
    for (std::uint32_t i = 0; i < lv_obj_get_child_cnt(object); ++i) {
        visit_shown(lv_obj_get_child(object, static_cast<std::int32_t>(i)), kind, visit);
    }
}

}  // namespace

void Application::set_heating_mode(screen::HeatingMode mode) {
    view.heating.mode = mode;
    ++stores;
}
void Application::set_room_target(float target_c) {
    view.heating.room_target_c = target_c;
    ++stores;
}
void Application::set_flow_target(float target_c) {
    view.heating.flow_target_c = target_c;
    ++stores;
}
void Application::set_water_on(bool on) {
    view.water.is_on = on;
    ++stores;
}
void Application::set_water_target(float target_c) {
    view.water.target_c = target_c;
    ++stores;
}

void Application::set_sensor_source(screen::SensorSource source) {
    view.room_sensor.source = source;
    ++stores;
}
void Application::set_bluetooth_sensor(std::string_view address) {
    bluetooth_address = address;
    view.bluetooth.stored_address = bluetooth_address;
    ++stores;
}
void Application::set_wifi(std::string_view name, std::string_view password) {
    wifi_name = name;
    wifi_password = password;
    ++stores;
}
void Application::restart() {
    ++restarts;
    before_restart();
}
void Application::reset(screen::ResetKind kind) {
    resets.push_back(kind);
    before_restart();
}
void Application::set_sleep_allowed(bool allowed) {
    view.system.may_sleep = allowed;
    ++stores;
}

void Application::show_points() {
    for (std::size_t i = 0; i < points.size(); ++i) {
        view.schedule.days.at(i) = points.at(i);
    }
}
void Application::set_schedule_on(bool on) {
    view.schedule.is_on = on;
    ++stores;
}
void Application::delete_schedule_point(screen::Weekday day, std::size_t index) {
    auto& of_day = points.at(static_cast<std::size_t>(day));
    of_day.erase(of_day.begin() + static_cast<std::ptrdiff_t>(index));
    show_points();
    ++stores;
}
bool Application::add_schedule_point(const screen::NewSchedulePoint& point) {
    if (is_schedule_full) {
        return false;
    }
    new_points.push_back(point);
    ++stores;
    return true;
}
void Application::set_brightness(std::uint8_t value) {
    view.display.brightness = value;
    ++stores;
}
void Application::set_dimmed_brightness(std::uint8_t value) {
    view.display.dimmed_brightness = value;
    ++stores;
}
void Application::set_dim_time(std::uint8_t seconds) {
    view.display.dim_after_s = seconds;
    ++stores;
}
void Application::set_off_time(std::uint8_t seconds) {
    view.display.off_after_s = seconds;
    ++stores;
}

Panel::Panel(const screen::View& view, const screen::Corrections& corrections) : screen_(app, corrections) {
    app.view = view;
    lv_scr_load(screen_.root());
    simulator_.before_each_pass([this] {
        screen_.refresh(screen::View(app.view));
        return true;
    });
    simulator_.run(kPauseMs);
}

Panel::~Panel() {
    simulator_.clear();
}

void Panel::press(lv_point_t point, std::uint32_t time_ms) {
    simulator_.press(point);
    simulator_.run(time_ms);
}

void Panel::lift(std::uint32_t time_ms) {
    simulator_.lift();
    simulator_.run(time_ms);
}

std::vector<std::string> Panel::texts() const {
    std::vector<std::string> found;
    visit_shown(screen_.root(), lv_label_class,
                [&](const lv_obj_t* label) { found.emplace_back(lv_label_get_text(label)); });
    return found;
}

std::vector<std::string> Panel::choices() const {
    std::vector<std::string> found;
    visit_shown(screen_.root(), lv_dropdown_class, [&](const lv_obj_t* field) {
        std::array<char, 100> text{};
        lv_dropdown_get_selected_str(field, text.data(), text.size());
        const char* fixed = lv_dropdown_get_text(const_cast<lv_obj_t*>(field));
        found.emplace_back(fixed != nullptr ? fixed : text.data());
    });
    return found;
}

std::vector<std::string> Panel::titles() const {
    std::vector<std::string> found;
    visit_shown(screen_.root(), lv_btnmatrix_class, [&](const lv_obj_t* tabs) {
        if (reinterpret_cast<const lv_btnmatrix_t*>(tabs)->btn_cnt == 1) {
            found.emplace_back(lv_btnmatrix_get_btn_text(tabs, 0));
        }
    });
    return found;
}

std::vector<int> Panel::rings() const {
    std::vector<int> found;
    visit_shown(screen_.root(), lv_arc_class, [&](const lv_obj_t* ring) { found.push_back(lv_arc_get_value(ring)); });
    return found;
}

std::vector<int> Panel::ring_lengths() const {
    constexpr int kFullTurn = 360;
    std::vector<int> found;
    visit_shown(screen_.root(), lv_arc_class, [&](const lv_obj_t* ring) {
        const auto* arc = reinterpret_cast<const lv_arc_t*>(ring);
        found.push_back((arc->indic_angle_end - arc->indic_angle_start + kFullTurn) % kFullTurn);
    });
    return found;
}

std::vector<std::string> Panel::ticked() const {
    std::vector<std::string> found;
    visit_shown(screen_.root(), lv_checkbox_class, [&](const lv_obj_t* box) {
        if (lv_obj_has_state(box, LV_STATE_CHECKED)) {
            found.emplace_back(lv_checkbox_get_text(box));
        }
    });
    return found;
}

bool Panel::shows(const std::string& text) const {
    const std::vector<std::string> all = texts();
    return std::find(all.begin(), all.end(), text) != all.end();
}

screen::View normal_view() {
    screen::View view;
    view.heating = {.mode = screen::HeatingMode::Heat,
                    .room_c = 20.0F,
                    .flow_c = 45.0F,
                    .room_target_c = 21.5F,
                    .room_target_min_c = 5.0F,
                    .room_target_max_c = 30.0F,
                    .room_target_step_c = 0.5F,
                    .flow_target_c = 50.0F,
                    .flow_target_max_c = 56.0F};
    view.water = {
        .is_on = true, .temperature_c = 48.0F, .target_c = 55.0F, .target_min_c = 30.0F, .target_max_c = 80.0F};
    view.boiler.link = screen::BoilerLink::Answering;
    view.boiler.activity = "idle";
    view.room_sensor.works = true;
    view.display = {.brightness = 255, .dimmed_brightness = 150, .dim_after_s = 30, .off_after_s = 60};
    return view;
}

screen::View heating_view(screen::HeatingMode mode, float room_target_c) {
    screen::View view = normal_view();
    view.heating.mode = mode;
    view.heating.room_target_c = room_target_c;
    return view;
}

}  // namespace ot3::screen_test
