#include <algorithm>
#include <array>
#include <cstdio>
#include <functional>
#include <optional>
#include <set>
#include <stdexcept>
#include <utility>

#include "elements.h"
#include "png.h"

namespace ot3::screen_test {
namespace {

enum class Kind { Number, Size, Color, Asset, Theme, Layout, Align, Flow, Place };
struct Property {
    std::string_view name;
    lv_style_prop_t id;
    Kind kind = Kind::Number;
};

constexpr auto kProperties = std::to_array<Property>({
    {"width", LV_STYLE_WIDTH, Kind::Size},
    {"height", LV_STYLE_HEIGHT, Kind::Size},
    {"min_width", LV_STYLE_MIN_WIDTH, Kind::Size},
    {"max_height", LV_STYLE_MAX_HEIGHT, Kind::Size},
    {"x", LV_STYLE_X, Kind::Size},
    {"y", LV_STYLE_Y, Kind::Size},
    {"align", LV_STYLE_ALIGN, Kind::Align},
    {"layout", LV_STYLE_LAYOUT, Kind::Layout},
    {"radius", LV_STYLE_RADIUS},
    {"pad_top", LV_STYLE_PAD_TOP},
    {"pad_bottom", LV_STYLE_PAD_BOTTOM},
    {"pad_left", LV_STYLE_PAD_LEFT},
    {"pad_right", LV_STYLE_PAD_RIGHT},
    {"pad_row", LV_STYLE_PAD_ROW},
    {"pad_column", LV_STYLE_PAD_COLUMN},
    {"base_dir", LV_STYLE_BASE_DIR},
    {"clip_corner", LV_STYLE_CLIP_CORNER},
    {"bg_color", LV_STYLE_BG_COLOR, Kind::Color},
    {"bg_opa", LV_STYLE_BG_OPA},
    {"bg_img_src", LV_STYLE_BG_IMG_SRC, Kind::Asset},
    {"bg_img_recolor", LV_STYLE_BG_IMG_RECOLOR, Kind::Color},
    {"bg_img_recolor_opa", LV_STYLE_BG_IMG_RECOLOR_OPA},
    {"border_color", LV_STYLE_BORDER_COLOR, Kind::Color},
    {"border_opa", LV_STYLE_BORDER_OPA},
    {"border_width", LV_STYLE_BORDER_WIDTH},
    {"border_side", LV_STYLE_BORDER_SIDE},
    {"border_post", LV_STYLE_BORDER_POST},
    {"outline_width", LV_STYLE_OUTLINE_WIDTH},
    {"outline_color", LV_STYLE_OUTLINE_COLOR, Kind::Color},
    {"outline_opa", LV_STYLE_OUTLINE_OPA},
    {"outline_pad", LV_STYLE_OUTLINE_PAD},
    {"shadow_width", LV_STYLE_SHADOW_WIDTH},
    {"img_recolor", LV_STYLE_IMG_RECOLOR, Kind::Color},
    {"img_recolor_opa", LV_STYLE_IMG_RECOLOR_OPA},
    {"line_width", LV_STYLE_LINE_WIDTH},
    {"line_color", LV_STYLE_LINE_COLOR, Kind::Color},
    {"arc_width", LV_STYLE_ARC_WIDTH},
    {"arc_rounded", LV_STYLE_ARC_ROUNDED},
    {"arc_color", LV_STYLE_ARC_COLOR, Kind::Color},
    {"arc_opa", LV_STYLE_ARC_OPA},
    {"text_color", LV_STYLE_TEXT_COLOR, Kind::Color},
    {"text_opa", LV_STYLE_TEXT_OPA},
    {"text_font", LV_STYLE_TEXT_FONT, Kind::Asset},
    {"text_line_space", LV_STYLE_TEXT_LINE_SPACE},
    {"text_letter_space", LV_STYLE_TEXT_LETTER_SPACE},
    {"text_align", LV_STYLE_TEXT_ALIGN},
    {"anim_time", LV_STYLE_ANIM_TIME},
    {"transition", LV_STYLE_TRANSITION, Kind::Theme},
    {"color_filter_dsc", LV_STYLE_COLOR_FILTER_DSC, Kind::Theme},
    {"color_filter_opa", LV_STYLE_COLOR_FILTER_OPA},
    {"blend_mode", LV_STYLE_BLEND_MODE},
    {"transform_width", LV_STYLE_TRANSFORM_WIDTH, Kind::Size},
    {"transform_height", LV_STYLE_TRANSFORM_HEIGHT, Kind::Size},
});

using Words = std::pair<std::string_view, std::uint32_t>;
constexpr std::array<Words, 8> kParts = {{{"main", LV_PART_MAIN},
                                          {"scrollbar", LV_PART_SCROLLBAR},
                                          {"indicator", LV_PART_INDICATOR},
                                          {"knob", LV_PART_KNOB},
                                          {"selected", LV_PART_SELECTED},
                                          {"items", LV_PART_ITEMS},
                                          {"cursor", LV_PART_CURSOR},
                                          {"custom", LV_PART_CUSTOM_FIRST}}};
constexpr std::array<Words, 7> kStates = {{{"checked", LV_STATE_CHECKED},
                                           {"focused", LV_STATE_FOCUSED},
                                           {"focus_key", LV_STATE_FOCUS_KEY},
                                           {"edited", LV_STATE_EDITED},
                                           {"pressed", LV_STATE_PRESSED},
                                           {"scrolled", LV_STATE_SCROLLED},
                                           {"disabled", LV_STATE_DISABLED}}};
constexpr std::array<Words, 6> kAligns = {{{"center", LV_ALIGN_CENTER},
                                           {"top_left", LV_ALIGN_TOP_LEFT},
                                           {"left_mid", LV_ALIGN_LEFT_MID},
                                           {"right_mid", LV_ALIGN_RIGHT_MID},
                                           {"top_mid", LV_ALIGN_TOP_MID},
                                           {"default", LV_ALIGN_DEFAULT}}};
constexpr std::array<Words, 4> kFlows = {{{"row", LV_FLEX_FLOW_ROW},
                                          {"column", LV_FLEX_FLOW_COLUMN},
                                          {"row_wrap", LV_FLEX_FLOW_ROW_WRAP},
                                          {"column_wrap", LV_FLEX_FLOW_COLUMN_WRAP}}};
constexpr std::array<Words, 6> kPlaces = {{{"start", LV_FLEX_ALIGN_START},
                                           {"end", LV_FLEX_ALIGN_END},
                                           {"center", LV_FLEX_ALIGN_CENTER},
                                           {"space_evenly", LV_FLEX_ALIGN_SPACE_EVENLY},
                                           {"space_around", LV_FLEX_ALIGN_SPACE_AROUND},
                                           {"space_between", LV_FLEX_ALIGN_SPACE_BETWEEN}}};
constexpr std::array<Words, 22> kFlags = {{{"clickable", LV_OBJ_FLAG_CLICKABLE},
                                           {"click_focusable", LV_OBJ_FLAG_CLICK_FOCUSABLE},
                                           {"checkable", LV_OBJ_FLAG_CHECKABLE},
                                           {"scrollable", LV_OBJ_FLAG_SCROLLABLE},
                                           {"scroll_elastic", LV_OBJ_FLAG_SCROLL_ELASTIC},
                                           {"scroll_momentum", LV_OBJ_FLAG_SCROLL_MOMENTUM},
                                           {"scroll_one", LV_OBJ_FLAG_SCROLL_ONE},
                                           {"scroll_chain_hor", LV_OBJ_FLAG_SCROLL_CHAIN_HOR},
                                           {"scroll_chain_ver", LV_OBJ_FLAG_SCROLL_CHAIN_VER},
                                           {"scroll_on_focus", LV_OBJ_FLAG_SCROLL_ON_FOCUS},
                                           {"scroll_with_arrow", LV_OBJ_FLAG_SCROLL_WITH_ARROW},
                                           {"snapable", LV_OBJ_FLAG_SNAPABLE},
                                           {"press_lock", LV_OBJ_FLAG_PRESS_LOCK},
                                           {"event_bubble", LV_OBJ_FLAG_EVENT_BUBBLE},
                                           {"gesture_bubble", LV_OBJ_FLAG_GESTURE_BUBBLE},
                                           {"adv_hittest", LV_OBJ_FLAG_ADV_HITTEST},
                                           {"ignore_layout", LV_OBJ_FLAG_IGNORE_LAYOUT},
                                           {"floating", LV_OBJ_FLAG_FLOATING},
                                           {"overflow_visible", LV_OBJ_FLAG_OVERFLOW_VISIBLE},
                                           {"flex_new_track", LV_OBJ_FLAG_FLEX_IN_NEW_TRACK},
                                           {"layout_1", LV_OBJ_FLAG_LAYOUT_1},
                                           {"user_1", LV_OBJ_FLAG_USER_1}}};

template <typename Table>
std::uint32_t code_of(const Table& table, std::string_view name) {
    const auto found = std::find_if(table.begin(), table.end(), [&](const auto& entry) { return entry.first == name; });
    if (found == table.end()) {
        throw std::runtime_error("unknown word in the style data: " + std::string(name));
    }
    return found->second;
}

template <typename Table>
std::string name_of(const Table& table, std::uint32_t code) {
    const auto found =
        std::find_if(table.begin(), table.end(), [&](const auto& entry) { return entry.second == code; });
    return found == table.end() ? "code " + std::to_string(code) : '"' + std::string(found->first) + '"';
}

// The flex properties are registered by LVGL at run time.
Property property_of(std::string_view name) {
    const std::array<Property, 5> flex = {{{"flex_flow", LV_STYLE_FLEX_FLOW, Kind::Flow},
                                           {"flex_main_place", LV_STYLE_FLEX_MAIN_PLACE, Kind::Place},
                                           {"flex_cross_place", LV_STYLE_FLEX_CROSS_PLACE, Kind::Place},
                                           {"flex_track_place", LV_STYLE_FLEX_TRACK_PLACE, Kind::Place},
                                           {"flex_grow", LV_STYLE_FLEX_GROW, Kind::Number}}};
    const auto has_name = [&](const Property& property) { return property.name == name; };
    const auto* found = std::find_if(kProperties.begin(), kProperties.end(), has_name);
    if (found != kProperties.end()) {
        return *found;
    }
    const auto* const in_flex = std::find_if(flex.begin(), flex.end(), has_name);
    if (in_flex == flex.end()) {
        throw std::runtime_error("unknown style in the data: " + std::string(name));
    }
    return *in_flex;
}

std::string size_text(std::int32_t value) {
    if (value == LV_SIZE_CONTENT) {
        return "\"content\"";
    }
    return LV_COORD_IS_PCT(value) ? '"' + std::to_string(LV_COORD_GET_PCT(value)) + "%\"" : std::to_string(value);
}

std::string color_text(lv_color_t color) {
    const Rgb rgb = spread(color);
    std::array<char, 10> text{};
    static_cast<void>(std::snprintf(text.data(), text.size(), "\"#%02x%02x%02x\"", static_cast<unsigned>(rgb.red),
                                    static_cast<unsigned>(rgb.green), static_cast<unsigned>(rgb.blue)));
    return text.data();
}

std::string value_text(const Property& property, lv_style_value_t value) {
    const auto code = static_cast<std::uint32_t>(value.num);
    switch (property.kind) {
        case Kind::Size:
            return size_text(value.num);
        case Kind::Color:
            return color_text(value.color);
        case Kind::Asset:
            return '"' + std::string(asset_name(value.ptr)) + '"';
        case Kind::Theme:
            return value.ptr == nullptr ? "none" : "\"theme\"";
        case Kind::Layout:
            return code == LV_LAYOUT_FLEX ? "\"flex\"" : "code " + std::to_string(code);
        case Kind::Align:
            return name_of(kAligns, code);
        case Kind::Flow:
            return name_of(kFlows, code);
        case Kind::Place:
            return name_of(kPlaces, code);
        case Kind::Number:
            break;
    }
    return std::to_string(value.num);
}

struct Selector {
    std::uint32_t part = 0;
    lv_state_t state = LV_STATE_DEFAULT;
};

// "main+pressed"
Selector selector_of(std::string_view text) {
    const std::size_t plus = text.find('+');
    Selector selector{.part = code_of(kParts, text.substr(0, plus))};
    if (plus != std::string_view::npos) {
        selector.state = static_cast<lv_state_t>(code_of(kStates, text.substr(plus + 1)));
    }
    return selector;
}

lv_state_t state_of(const Json& names) {
    std::uint32_t state = 0;
    for (const Json& name : names.list()) {
        state |= code_of(kStates, name.text());
    }
    return static_cast<lv_state_t>(state);
}

// Reads the styles of an element as if it were in the given state, without starting a transition.
class StyleReader {
public:
    StyleReader(lv_obj_t* object, Selector selector)
        : object_(object), part_(selector.part), state_(object->state), skip_transitions_(object->skip_trans != 0) {
        object->state = selector.state;
        object->skip_trans = 1;
    }
    ~StyleReader() {
        object_->state = state_;
        object_->skip_trans = skip_transitions_ ? 1 : 0;
    }
    StyleReader(const StyleReader&) = delete;
    StyleReader(StyleReader&&) = delete;
    StyleReader& operator=(const StyleReader&) = delete;
    StyleReader& operator=(StyleReader&&) = delete;

    [[nodiscard]] lv_style_value_t value(lv_style_prop_t id) const { return lv_obj_get_style_prop(object_, part_, id); }

    // False for values that cannot be seen: the colour of an invisible background, the offset inside of a flex
    // container, ...
    [[nodiscard]] bool matters(std::string_view name) const {
        const bool background = value(LV_STYLE_BG_OPA).num != 0;
        const bool border = value(LV_STYLE_BORDER_WIDTH).num != 0 && value(LV_STYLE_BORDER_OPA).num != 0;
        const bool has_text = lv_obj_get_class(object_) == &lv_label_class;
        if (name == "bg_color" || name == "radius") {
            return background || (name == "radius" && border);
        }
        if (name.starts_with("border_") && name != "border_width") {
            return border;
        }
        if (name == "img_recolor") {
            return value(LV_STYLE_IMG_RECOLOR_OPA).num != 0;
        }
        if (name.starts_with("text_")) {
            return has_text;
        }
        if (name.starts_with("line_")) {
            return false;
        }
        if (name == "x" || name == "y" || name == "align") {
            return !is_placed_by_parent();
        }
        return (name != "pad_row" && name != "pad_column") || has_gaps();
    }

private:
    [[nodiscard]] bool is_placed_by_parent() const {
        const lv_obj_t* parent = lv_obj_get_parent(object_);
        return parent == nullptr || (lv_obj_get_style_layout(parent, LV_PART_MAIN) == LV_LAYOUT_FLEX &&
                                     !lv_obj_has_flag(object_, LV_OBJ_FLAG_IGNORE_LAYOUT));
    }
    [[nodiscard]] bool has_gaps() const { return lv_obj_get_style_layout(object_, LV_PART_MAIN) == LV_LAYOUT_FLEX; }

    lv_obj_t* object_;
    std::uint32_t part_;
    lv_state_t state_;
    bool skip_transitions_;
};

void check_selector(const std::string& where, const Json& styles, const StyleReader& reader, Differences& differences) {
    for (const auto& [name, expected] : styles.members()) {
        const Property property = property_of(name);
        const std::string ours = value_text(property, reader.value(property.id));
        if (reader.matters(name) && ours != expected.to_text()) {
            differences.push_back(where + "." + name + ": expected " + expected.to_text() + ", got " + ours);
        }
    }
}

// `state`: of the element, in addition to the one that the selector names.
void check_all_selectors(const std::string& element, const Json& styles, lv_state_t state, lv_obj_t* object,
                         Differences& differences) {
    for (const auto& [name, values] : styles.members()) {
        Selector selector = selector_of(name);
        selector.state = static_cast<lv_state_t>(selector.state | state);
        const StyleReader reader(object, selector);
        check_selector(element + "[" + name + "]", values, reader, differences);
    }
}

}  // namespace

Differences check_styles(const Json& expected, const Json& changes, const Elements& elements) {
    Differences differences;
    // In some states the names of the two texts in the first row of the schedule are swapped. The data cannot express
    // that a style is gone, so there the styles of these two are left to the other rows.
    const bool are_names_swapped = changes.find("schedule_sample_time") != nullptr;
    std::set<std::string, std::less<>> known;
    for (const Json& element : expected.list()) {
        const std::string& name = element["id"].text();
        known.insert(name);
        lv_obj_t* object = elements.find(name);
        if (object == nullptr ||
            (are_names_swapped && (name == "schedule_sample_time" || name == "schedule_sample_temperature"))) {
            continue;
        }
        Json styles = element["set"];
        if (const Json* changed = changes.find(name)) {
            styles.merge(*changed);
        }
        check_all_selectors(name, styles, LV_STATE_DEFAULT, object, differences);
    }
    for (const auto& [name, styles] : changes.members()) {
        lv_obj_t* object = known.contains(name) ? nullptr : elements.find(name);
        if (object != nullptr) {
            check_all_selectors(name, styles, LV_STATE_DEFAULT, object, differences);
        }
    }
    return differences;
}

Differences check_resolved(const Json& expected, const Elements& elements) {
    Differences differences;
    for (const Json& element : expected.list()) {
        const std::string& name = element["id"].text();
        if (lv_obj_t* object = elements.find(name)) {
            check_all_selectors(name, element["resolved"], state_of(element["state"]), object, differences);
        }
    }
    return differences;
}

Differences check_flags(const Json& expected, const Elements& elements) {
    Differences differences;
    for (const Json& element : expected.list()) {
        const std::string& name = element["id"].text();
        const lv_obj_t* object = elements.find(name);
        if (object == nullptr) {
            continue;
        }
        std::uint32_t wanted = 0;
        for (const Json& flag : element["flags"].list()) {
            wanted |= flag.text() == "hidden" ? 0U : code_of(kFlags, flag.text());
        }
        for (const auto& [flag, bit] : kFlags) {
            if (lv_obj_has_flag(object, bit) != ((wanted & bit) != 0U)) {
                differences.push_back(name + ": flag " + std::string(flag) +
                                      ((wanted & bit) != 0U ? " missing" : " must not be set"));
            }
        }
    }
    return differences;
}

}  // namespace ot3::screen_test
