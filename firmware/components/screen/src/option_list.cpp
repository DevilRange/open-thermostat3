#include "option_list.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "panel_page.h"

namespace ot3::screen {
namespace {

constexpr lv_coord_t kRowGap = 4;

// The place of a line, counted from 0.
[[nodiscard]] std::optional<std::uint16_t> find_line(std::string_view lines, std::string_view line) {
    for (std::uint16_t place = 0;; ++place) {
        const std::size_t end = lines.find('\n');
        if (lines.substr(0, end) == line) {
            return place;
        }
        if (end == std::string_view::npos) {
            return std::nullopt;
        }
        lines.remove_prefix(end + 1);
    }
}

// A list has one line for each option, so it cannot show an empty one, one with a line break or one that is cut.
[[nodiscard]] bool fits_on_a_line(std::string_view option) {
    return !option.empty() && option.size() <= LineText::kCapacity && option.find('\n') == std::string_view::npos;
}

// The label of a list that was open before still points to the old lines, which LVGL has freed.
void renew_label(lv_obj_t* dropdown) {
    lv_label_set_text_static(lv_obj_get_child(lv_dropdown_get_list(dropdown), 0), lv_dropdown_get_options(dropdown));
}

void append(lv_obj_t* dropdown, std::string_view option) {
    if (std::string_view(lv_dropdown_get_options(dropdown)).empty()) {
        lv_dropdown_clear_options(dropdown);  // otherwise LVGL counts the empty line, too
    }
    lv_dropdown_add_option(dropdown, LineText().append(option).c_str(), LV_DROPDOWN_POS_LAST);
    renew_label(dropdown);
}

}  // namespace

lv_obj_t* add_list_row(lv_obj_t* panel, const Padding& padding) {
    lv_obj_t* row = add_box(panel, LV_PCT(100), LV_SIZE_CONTENT);
    set_row(row, {.main = LV_FLEX_ALIGN_START, .cross = LV_FLEX_ALIGN_CENTER, .lines = LV_FLEX_ALIGN_START});
    set_padding(row, padding);
    set_gap(row, 0, kRowGap);
    return row;
}

lv_obj_t* add_option_list(lv_obj_t* row) {
    lv_obj_t* list = lv_dropdown_create(row);
    lv_dropdown_set_options(list, "");
    lv_obj_set_height(list, LV_SIZE_CONTENT);
    lv_obj_set_flex_grow(list, 1);
    return list;
}

void add_option(lv_obj_t* dropdown, std::string_view option) {
    if (fits_on_a_line(option) && !find_line(lv_dropdown_get_options(dropdown), option)) {
        append(dropdown, option);
    }
}

void clear_options(lv_obj_t* dropdown) {
    lv_dropdown_clear_options(dropdown);
    append(dropdown, {});
}

bool has_options(const lv_obj_t* dropdown, std::string_view first, std::span<const std::string_view> options) {
    std::string_view rest = lv_dropdown_get_options(dropdown);
    bool is_first_line = true;
    const auto take = [&](std::string_view option) {
        if (!fits_on_a_line(option)) {
            return true;
        }
        const std::size_t break_size = is_first_line ? 0 : 1;
        is_first_line = false;
        const std::string_view line = rest.substr(0, rest.find('\n', break_size));
        rest.remove_prefix(line.size());
        return line.substr(std::min(break_size, line.size())) == option;
    };
    return take(first) && std::ranges::all_of(options, take) && rest.empty();
}

void set_options(lv_obj_t* dropdown, std::string_view first, std::span<const std::string_view> options) {
    clear_options(dropdown);
    lv_dropdown_set_selected(dropdown, 0);
    add_option(dropdown, first);
    for (const std::string_view option : options) {
        if (fits_on_a_line(option)) {
            append(dropdown, option);
        }
    }
}

void choose_option(lv_obj_t* dropdown, std::string_view option) {
    if (const auto line = find_line(lv_dropdown_get_options(dropdown), option)) {
        lv_dropdown_set_selected(dropdown, *line);
    }
}

LineText chosen_option(const lv_obj_t* dropdown) {
    std::array<char, LineText::kCapacity + 1> text{};
    lv_dropdown_get_selected_str(dropdown, text.data(), text.size());
    return LineText().append(text.data());
}

}  // namespace ot3::screen
