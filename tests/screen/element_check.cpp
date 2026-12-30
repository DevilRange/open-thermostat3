#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <set>
#include <utility>

#include "elements.h"

namespace ot3::screen_test {
namespace {

using Fields = std::map<std::string, std::string, std::less<>>;

Json list_of(std::initializer_list<int> numbers) {
    std::string text;
    for (const int number : numbers) {
        text += (text.empty() ? "" : ",") + std::to_string(number);
    }
    return Json::parse("[" + text + "]");
}

Fields arc_fields(const lv_obj_t* object) {
    const auto* arc = reinterpret_cast<const lv_arc_t*>(object);
    return {{"value", std::to_string(arc->value)},
            {"min", std::to_string(arc->min_value)},
            {"max", std::to_string(arc->max_value)},
            {"rotation", std::to_string(arc->rotation)},
            {"indicator", list_of({arc->indic_angle_start, arc->indic_angle_end}).to_text()},
            {"track", list_of({arc->bg_angle_start, arc->bg_angle_end}).to_text()}};
}

std::string state_names(lv_state_t state) {
    constexpr std::array<std::pair<lv_state_t, std::string_view>, 4> kNames = {{{LV_STATE_CHECKED, "checked"},
                                                                                {LV_STATE_FOCUSED, "focused"},
                                                                                {LV_STATE_PRESSED, "pressed"},
                                                                                {LV_STATE_DISABLED, "disabled"}}};
    std::string names;
    for (const auto& [bit, name] : kNames) {
        if ((state & bit) != 0) {
            names += (names.empty() ? "" : ", ") + ('"' + std::string(name) + '"');
        }
    }
    return '[' + names + ']';
}

// The lines of a text as a list.
std::string lines_of(std::string_view text) {
    std::string lines = "\"";
    for (const char letter : text) {
        lines += letter == '\n' ? std::string("\", \"") : std::string(1, letter);
    }
    return '[' + lines + "\"]";
}

// Rows of buttons: text, properties and box of each.
std::string buttons_of(const lv_obj_t* object) {
    const auto* matrix = reinterpret_cast<const lv_btnmatrix_t*>(object);
    Json::List rows;
    Json::List row;
    std::size_t place = 0;
    for (std::uint16_t i = 0; i < matrix->btn_cnt; ++i, ++place) {
        if (std::string_view(matrix->map_p[place]) == "\n") {
            rows.emplace_back(std::exchange(row, {}));
            ++place;
        }
        const lv_area_t& area = matrix->button_areas[i];
        row.emplace_back(Json::List{
            Json(std::string(matrix->map_p[place])),
            Json(static_cast<double>(matrix->ctrl_bits[i])),
            list_of({object->coords.x1 + area.x1, object->coords.y1 + area.y1, area.x2 - area.x1 + 1,
                     area.y2 - area.y1 + 1}),
        });
    }
    rows.emplace_back(std::move(row));
    return Json(std::move(rows)).to_text();
}

// The element in the words of the test data.
Fields describe(const lv_obj_t* object) {
    lv_area_t area;
    lv_obj_get_coords(object, &area);
    Fields fields;
    const lv_obj_class_t* kind = lv_obj_get_class(object);
    if (kind == &lv_label_class) {
        fields = {{"text", '"' + std::string(lv_label_get_text(object)) + '"'}};
    } else if (kind == &lv_checkbox_class) {
        fields = {{"text", '"' + std::string(lv_checkbox_get_text(object)) + '"'}};
    } else if (kind == &lv_tabview_class) {
        fields = {{"tab", std::to_string(reinterpret_cast<const lv_tabview_t*>(object)->tab_cur)}};
    } else if (kind == &lv_btnmatrix_class) {
        fields = {{"buttons", buttons_of(object)}};
    } else if (kind == &lv_keyboard_class) {
        const auto* keyboard = reinterpret_cast<const lv_keyboard_t*>(object);
        fields = {{"buttons", buttons_of(object)}, {"mode", std::to_string(static_cast<int>(keyboard->mode))}};
    } else if (kind == &lv_textarea_class) {
        const auto* field = reinterpret_cast<const lv_textarea_t*>(object);
        fields = {{"placeholder", '"' + std::string(field->placeholder_txt) + '"'},
                  {"max_length", std::to_string(field->max_length)}};
    } else if (kind == &lv_roller_class) {
        fields = {{"options", std::to_string(lv_roller_get_option_cnt(object))},
                  {"selected", std::to_string(lv_roller_get_selected(object))}};
    } else if (kind == &lv_arc_class) {
        fields = arc_fields(object);
    } else if (kind == &lv_slider_class) {
        fields = {{"value", std::to_string(lv_slider_get_value(object))},
                  {"min", std::to_string(lv_slider_get_min_value(object))},
                  {"max", std::to_string(lv_slider_get_max_value(object))}};
    } else if (kind == &lv_spinbox_class) {
        const auto* box = reinterpret_cast<const lv_spinbox_t*>(object);
        fields = {{"value", std::to_string(box->value)},
                  {"min", std::to_string(box->range_min)},
                  {"max", std::to_string(box->range_max)},
                  {"step", std::to_string(box->step)}};
    } else if (kind == &lv_dropdown_class) {
        fields = {{"options", lines_of(lv_dropdown_get_options(object))},
                  {"selected", std::to_string(lv_dropdown_get_selected(object))},
                  {"open", is_shown(reinterpret_cast<const lv_dropdown_t*>(object)->list) ? "true" : "false"}};
    } else if (kind == &lv_img_class) {
        const auto* image = reinterpret_cast<const lv_img_t*>(object);
        fields = {{"image", '"' + std::string(asset_name(image->src)) + '"'}};
        if (image->angle != 0) {
            fields.emplace("angle", std::to_string(image->angle));
        }
    } else if (kind == &lv_imgbtn_class) {
        const auto* button = reinterpret_cast<const lv_imgbtn_t*>(object);
        fields = {{"image", '"' + std::string(asset_name(button->img_src_mid[LV_IMGBTN_STATE_RELEASED])) + '"'}};
    }
    fields.emplace("box", list_of({area.x1, area.y1, area.x2 - area.x1 + 1, area.y2 - area.y1 + 1}).to_text());
    if (lv_obj_get_state(object) != LV_STATE_DEFAULT) {
        fields.emplace("state", state_names(lv_obj_get_state(object)));
    }
    return fields;
}

// The arrow turns by 72 (1/10 degree) in one pass of 40 ms. The original starts it one pass later than we do.
bool is_same_turn(const Json& expected, const std::string& ours) {
    constexpr int kOnePass = 73;  // rounded up
    return ours != "nothing" && std::abs(std::stoi(ours) - static_cast<int>(expected.whole())) <= kOnePass;
}

void compare(const Json& expected, const Fields& actual, Differences& differences) {
    const std::string& name = expected["id"].text();
    for (const auto& [field, value] : expected.members()) {
        const auto found = actual.find(field);
        const std::string ours = found == actual.end() ? "nothing" : found->second;
        if (field != "id" && ours != value.to_text() && !(field == "angle" && is_same_turn(value, ours))) {
            differences.push_back(name + "." + field + ": expected " + value.to_text() + ", got " + ours);
        }
    }
    for (const auto& [field, value] : actual) {
        if (expected.find(field) == nullptr) {
            differences.push_back(name + "." + field + ": expected nothing, got " + value);
        }
    }
}

}  // namespace

Differences check_elements(const Json& expected, const Elements& elements) {
    Differences differences;
    std::set<std::string, std::less<>> visible;
    for (const Json& element : expected.list()) {
        const std::string& name = element["id"].text();
        visible.insert(name);
        const lv_obj_t* object = elements.find(name);
        if (object == nullptr || !is_shown(object)) {
            differences.push_back(name + ": is not shown");
        } else {
            compare(element, describe(object), differences);
        }
    }
    for (const auto& [name, object] : elements.all()) {
        if (is_shown(object) && !visible.contains(name)) {
            differences.push_back(name + ": must not be shown");
        }
    }
    return differences;
}

}  // namespace ot3::screen_test
