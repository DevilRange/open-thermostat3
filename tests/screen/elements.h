#pragma once
#include <lvgl.h>

#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "json.h"

namespace ot3::screen_test {

using Differences = std::vector<std::string>;

// Connects the names in `elements` of specs/vectors/05d-pages.json with the elements of our screen by their place in
// the tree: same parent, same order. So the screen itself needs no names, and the check covers the tree too.
class Elements {
public:
    // `structure` collects places where the trees differ.
    Elements(const Json& elements, lv_obj_t* root, Differences& structure);

    // The lists that belong to drop-down fields are children of the screen, and LVGL moves the opened one to the end.
    // Names them again by their present place, as the test data does.
    void name_lists(const lv_obj_t* root);
    // The rows of the schedule come and go. Names them by their present place: `schedule_mo/1`, and `schedule_mo/1/0`
    // for the time in it. The first row of Monday has the names of the example row if `expected`, the elements of the
    // state, uses them.
    void name_schedule_rows(const Json& expected);

    [[nodiscard]] lv_obj_t* find(std::string_view name) const;  // nullptr if there is none
    [[nodiscard]] const std::map<std::string, lv_obj_t*, std::less<>>& all() const { return by_name_; }

private:
    std::map<std::string, lv_obj_t*, std::less<>> by_name_;
};

// Itself and all parents.
[[nodiscard]] bool is_shown(const lv_obj_t* element);
// Name of the icon or font in the test data, empty if it is none of ours.
[[nodiscard]] std::string_view asset_name(const void* asset);

// Compares what the state expects to be visible with what is: names, boxes, texts, values, states and icons.
[[nodiscard]] Differences check_elements(const Json& expected, const Elements& elements);
// Compares flags and every style that is set in the original, per part and state. `changes` = `style_changes` of the
// state.
[[nodiscard]] Differences check_styles(const Json& expected, const Json& changes, const Elements& elements);
[[nodiscard]] Differences check_flags(const Json& expected, const Elements& elements);
// Compares all resulting values at rest, those of the theme included.
[[nodiscard]] Differences check_resolved(const Json& expected, const Elements& elements);

}  // namespace ot3::screen_test
