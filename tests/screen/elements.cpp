#include "elements.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <utility>

#include "screen_assets.h"

extern "C" const lv_obj_class_t lv_roller_label_class;  // LVGL has it in no header

namespace ot3::screen_test {
namespace {

constexpr std::array<std::string_view, 7> kDays = {"schedule_mo", "schedule_tu", "schedule_we", "schedule_th",
                                                   "schedule_fr", "schedule_sa", "schedule_su"};
constexpr std::string_view kExample = "schedule_sample_";

const lv_obj_class_t* class_of(std::string_view kind) {
    const std::array<std::pair<std::string_view, const lv_obj_class_t*>, 18> classes = {
        {{"obj", &lv_obj_class},
         {"label", &lv_label_class},
         {"img", &lv_img_class},
         {"btn", &lv_btn_class},
         {"imgbtn", &lv_imgbtn_class},
         {"arc", &lv_arc_class},
         {"slider", &lv_slider_class},
         {"dropdown", &lv_dropdown_class},
         {"dropdown_list", &lv_dropdownlist_class},
         {"spinbox", &lv_spinbox_class},
         {"switch", &lv_switch_class},
         {"checkbox", &lv_checkbox_class},
         {"tabview", &lv_tabview_class},
         {"btnmatrix", &lv_btnmatrix_class},
         {"roller", &lv_roller_class},
         {"roller_label", &lv_roller_label_class},
         {"textarea", &lv_textarea_class},
         {"keyboard", &lv_keyboard_class}}};
    const auto* const found =
        std::find_if(classes.begin(), classes.end(), [&](const auto& entry) { return entry.first == kind; });
    return found == classes.end() ? nullptr : found->second;
}

}  // namespace

Elements::Elements(const Json& elements, lv_obj_t* root, Differences& structure) {
    std::map<lv_obj_t*, std::uint32_t> children_seen;
    for (const Json& element : elements.list()) {
        const std::string& name = element["id"].text();
        lv_obj_t* object = root;
        if (!element["parent"].is_null()) {
            lv_obj_t* parent = find(element["parent"].text());
            if (parent == nullptr) {
                continue;
            }
            object = lv_obj_get_child(parent, static_cast<std::int32_t>(children_seen[parent]++));
        }
        if (object == nullptr) {
            structure.push_back(name + ": missing");
            continue;
        }
        if (lv_obj_get_class(object) != class_of(element["kind"].text())) {
            structure.push_back(name + ": is not of kind " + element["kind"].text());
        }
        by_name_.emplace(name, object);
    }
    for (const auto& [name, object] : by_name_) {
        const std::uint32_t count = lv_obj_get_child_cnt(object);
        if (children_seen[object] < count) {
            structure.push_back(name + ": has " + std::to_string(count) + " children, expected " +
                                std::to_string(children_seen[object]));
        }
    }
}

void Elements::name_lists(const lv_obj_t* root) {
    std::erase_if(by_name_, [](const auto& entry) { return entry.first.starts_with("screen/"); });
    int number = 3;  // the last child of the original's screen
    for (std::int32_t i = -1; lv_obj_check_type(lv_obj_get_child(root, i), &lv_dropdownlist_class); --i, --number) {
        lv_obj_t* list = lv_obj_get_child(root, i);
        const std::string name = "screen/" + std::to_string(number);
        by_name_.insert_or_assign(name, list);
        by_name_.insert_or_assign(name + "/0", lv_obj_get_child(list, 0));
    }
}

void Elements::name_schedule_rows(const Json& expected) {
    std::vector<std::string> first_row;
    for (const Json& element : expected.list()) {
        if (element["id"].text().starts_with(kExample)) {
            first_row.push_back(element["id"].text());
        }
    }
    std::erase_if(by_name_, [](const auto& entry) {
        return entry.first.starts_with(kExample) || std::any_of(kDays.begin(), kDays.end(), [&](std::string_view day) {
                   return entry.first.starts_with(std::string(day) + '/');
               });
    });
    for (const std::string_view day : kDays) {
        const lv_obj_t* page = find(day);
        const std::uint32_t rows = page == nullptr ? 0 : lv_obj_get_child_cnt(page);
        for (std::uint32_t i = 0; i < rows; ++i) {
            lv_obj_t* row = lv_obj_get_child(page, static_cast<std::int32_t>(i));
            std::vector<std::string> names = {std::string(day) + '/' + std::to_string(i)};
            for (std::uint32_t part = 0; part < lv_obj_get_child_cnt(row); ++part) {
                names.push_back(names.front() + '/' + std::to_string(part));
            }
            if (i == 0 && day == kDays.front() && first_row.size() == names.size()) {
                names = first_row;
            }
            by_name_.insert_or_assign(names.front(), row);
            for (std::size_t part = 1; part < names.size(); ++part) {
                by_name_.insert_or_assign(names.at(part), lv_obj_get_child(row, static_cast<std::int32_t>(part - 1)));
            }
        }
    }
}

lv_obj_t* Elements::find(std::string_view name) const {
    const auto found = by_name_.find(name);
    return found == by_name_.end() ? nullptr : found->second;
}

bool is_shown(const lv_obj_t* element) {
    for (const lv_obj_t* object = element; object != nullptr; object = lv_obj_get_parent(object)) {
        if (lv_obj_has_flag(object, LV_OBJ_FLAG_HIDDEN)) {
            return false;
        }
    }
    return true;
}

std::string_view asset_name(const void* asset) {
    const std::array<std::pair<std::string_view, const void*>, 30> assets = {{
        {"icon_cool", &ot3_icon_cool},
        {"icon_heat", &ot3_icon_heat},
        {"icon_manual", &ot3_icon_manual},
        {"icon_off", &ot3_icon_off},
        {"icon_water", &ot3_icon_water},
        {"icon_menu", &ot3_icon_menu},
        {"icon_add", &ot3_icon_add},
        {"icon_delete", &ot3_icon_delete},
        {"icon_refresh", &ot3_icon_refresh},
        {"arrow_left", &ot3_arrow_left},
        {"arrow_right", &ot3_arrow_right},
        {"sensor_builtin", &ot3_sensor_builtin},
        {"sensor_external", &ot3_sensor_external},
        {"sensor_mqtt", &ot3_sensor_mqtt},
        {"sensor_bluetooth", &ot3_sensor_bluetooth},
        {"menu_schedule", &ot3_menu_schedule},
        {"menu_wifi", &ot3_menu_wifi},
        {"menu_display", &ot3_menu_display},
        {"menu_sysinfo", &ot3_menu_sysinfo},
        {"menu_reset", &ot3_menu_reset},
        {"bar_wifi", &ot3_bar_wifi},
        {"bar_bluetooth", &ot3_bar_bluetooth},
        {"bar_opentherm", &ot3_bar_opentherm},
        {"text_14", &lv_font_montserrat_14},
        {"text_20", &lv_font_montserrat_20},
        {"text_26", &lv_font_montserrat_26},
        {"text_32", &lv_font_montserrat_32},
        {"text_36", &lv_font_montserrat_36},
        {"text_38", &lv_font_montserrat_38},
        {"digits_large", &ot3_digits_large},
    }};
    const auto* const found =
        std::find_if(assets.begin(), assets.end(), [&](const auto& entry) { return entry.second == asset; });
    return found == assets.end() ? std::string_view() : found->first;
}

}  // namespace ot3::screen_test
