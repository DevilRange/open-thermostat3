#pragma once

#include <doctest/doctest.h>
#include <lvgl.h>

#include <algorithm>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>

#include "cases/trace_lines.h"
#include "sim/board.h"
#include "sim/kernel.h"

/// What the screen of the whole application shows, by the texts in it.
namespace ot3::device_test {

inline void visit_labels(const lv_obj_t* object, const std::function<void(std::string_view)>& visit) {
    if (lv_obj_has_flag(object, LV_OBJ_FLAG_HIDDEN)) {
        return;
    }
    if (lv_obj_check_type(object, &lv_label_class)) {
        visit(lv_label_get_text(object));
    }
    for (std::uint32_t i = 0; i < lv_obj_get_child_cnt(object); ++i) {
        visit_labels(lv_obj_get_child(object, static_cast<std::int32_t>(i)), visit);
    }
}

/// Notes all texts on the screen at this time, "[06:00][21.5 °C]", a new line in them as "/". The rows of all days are
/// among them.
inline void note_texts(sim::Board& board, const char* name, double time_ms) {
    board.kernel().at(time_ms, [&board, name] {
        std::string all;
        visit_labels(lv_scr_act(), [&](std::string_view text) { all += '[' + std::string(text) + ']'; });
        std::ranges::replace(all, '\n', '/');
        board.kernel().record(name, {{"texts", all}});
    });
}

inline bool shows(const Lines& trace, const std::string& name, const std::string& text) {
    for (const std::string& line : trace) {
        if (line.find("\"call\": \"" + name) != std::string::npos) {
            return line.find(text) != std::string::npos;
        }
    }
    FAIL("never noted: " << name);
    return false;
}

}  // namespace ot3::device_test
