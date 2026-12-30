// Draws the states of specs/vectors/05d-pages.json with our screen and compares them with the data of the original.
//
//     screen_states DATA.json [--pictures FOLDER] [--details] [NAME...]
//
// NAME: a state, or the beginning of several ("heating/"). Without one, all states run. One line per state; exit status
// 0 only if at least one state ran and all agree.
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <iostream>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "elements.h"
#include "json.h"
#include "ot3/screen/screen.h"
#include "png.h"
#include "simulator.h"
#include "thermostat.h"

namespace ot3::screen_test {
namespace {

constexpr std::uint32_t kStartMs = 1000;  // the normal state is shown first, then the input of the state follows
constexpr std::uint32_t kTapMs = 120;
constexpr std::uint32_t kPauseAfterTapMs = 400;

struct Options {
    std::string data;
    std::optional<std::filesystem::path> pictures;
    bool details = false;
    screen::Corrections corrections = screen::kAsTheOriginal;
    std::vector<std::string> names;
};

Options read_options(int count, char** arguments) {
    const std::vector<std::string> given(arguments + 1, arguments + count);
    Options options;
    for (std::size_t i = 0; i < given.size(); ++i) {
        if (given[i] == "--details") {
            options.details = true;
        } else if (given[i] == "--corrected") {
            options.corrections = {};
        } else if (given[i] == "--pictures" && i + 1 < given.size()) {
            options.pictures = given[++i];
        } else if (given[i].starts_with("--")) {
            throw std::runtime_error("unknown option " + given[i]);
        } else if (options.data.empty()) {
            options.data = given[i];
        } else {
            options.names.push_back(given[i]);
        }
    }
    if (options.data.empty()) {
        throw std::runtime_error(
            "usage: screen_states DATA.json [--pictures FOLDER] [--details] [--corrected] [NAME...]");
    }
    return options;
}

bool is_chosen(const std::string& state, const std::vector<std::string>& names) {
    return names.empty() || std::any_of(names.begin(), names.end(), [&](const std::string& name) {
               return state == name || (name.ends_with('/') && state.starts_with(name));
           });
}

lv_point_t middle_of(const lv_area_t& area) {
    return {static_cast<lv_coord_t>((area.x1 + area.x2) / 2), static_cast<lv_coord_t>((area.y1 + area.y2) / 2)};
}

// The button with this text in a group of buttons.
lv_point_t place_of_key(const Json& target, const std::string& text, const Elements& elements) {
    const lv_obj_t* object = elements.find(target.text());
    if (object == nullptr) {
        throw std::runtime_error("nothing to touch: " + target.text());
    }
    const auto* matrix = reinterpret_cast<const lv_btnmatrix_t*>(object);
    for (std::uint16_t i = 0; i < matrix->btn_cnt; ++i) {
        if (text == lv_btnmatrix_get_btn_text(object, i)) {
            lv_area_t area = matrix->button_areas[i];
            lv_area_move(&area, object->coords.x1, object->coords.y1);
            return middle_of(area);
        }
    }
    throw std::runtime_error("no such key: " + text);
}

lv_point_t place_of(const Json& target, const Elements& elements) {
    if (target.is_list()) {
        return {static_cast<lv_coord_t>(target.list().at(0).whole()),
                static_cast<lv_coord_t>(target.list().at(1).whole())};
    }
    const lv_obj_t* element = elements.find(target.text());
    if (element == nullptr) {
        throw std::runtime_error("nothing to touch: " + target.text());
    }
    return middle_of(element->coords);
}

// One entry of `do`: ["tap", place], ["key", element, text], ["press", place, ms] or ["lift", ms].
void touch(const Json& step, const Elements& elements, Simulator& simulator) {
    const Json::List& words = step.list();
    const std::string& what = words.at(0).text();
    const bool is_tap = what == "tap" || what == "key";
    if (is_tap || what == "press") {
        simulator.press(what == "key" ? place_of_key(words.at(1), words.at(2).text(), elements)
                                      : place_of(words.at(1), elements));
        simulator.run(is_tap ? kTapMs : static_cast<std::uint32_t>(words.at(2).whole()));
    }
    if (is_tap || what == "lift") {
        simulator.lift();
        simulator.run(is_tap ? kPauseAfterTapMs : static_cast<std::uint32_t>(words.at(1).whole()));
    }
    if (!is_tap && what != "press" && what != "lift") {
        throw std::runtime_error("cannot do yet: " + what);
    }
}

void append(Differences& all, const Differences& more) {
    all.insert(all.end(), more.begin(), more.end());
}

// Compares what the touches have stored and asked for, and the brightness.
Differences check_stored(const Json& state, const Thermostat& thermostat) {
    Differences differences;
    const std::string expected = state["stored"].to_text();
    const std::string ours = thermostat.stored().to_text();
    if (expected != ours) {
        differences.push_back("stored: expected " + expected + ", got " + ours);
    }
    std::vector<std::string> requests;
    for (const Json& request : state["requests"].list()) {
        requests.push_back(request.text());
    }
    if (requests != thermostat.requests()) {
        differences.push_back("requests: expected " + std::to_string(requests.size()) + ", got " +
                              std::to_string(thermostat.requests().size()) + " or others");
    }
    if (state["brightness"].whole() != thermostat.brightness()) {
        differences.push_back("brightness: expected " + state["brightness"].to_text() + ", got " +
                              std::to_string(thermostat.brightness()));
    }
    return differences;
}

// The part of the original's main loop that belongs to the screen: while the panel is dimmed, also by a finger on the
// slider for the dimmed brightness, it runs in every 7th pass only (specs/05c-display.md, section 4).
// B133 is in here on purpose; the device runs every pass while a finger is on the screen.
class MainLoop {
public:
    MainLoop(screen::Screen& screen, Thermostat& thermostat) : screen_(screen), thermostat_(thermostat) {}

    // False if this pass is left out.
    bool pass() {
        ++waited_;
        thermostat_.run(kPassMs);
        if (thermostat_.is_dimmed() && waited_ < kPassesWhenDimmed) {
            return false;
        }
        waited_ = 0;
        screen_.refresh(thermostat_.view());
        return true;
    }

private:
    static constexpr int kPassesWhenDimmed = 7;
    screen::Screen& screen_;
    Thermostat& thermostat_;
    int waited_ = 0;
};

// A text that is wanted to be another one than in the original.
struct WantedDifference {
    std::string_view state;
    std::string_view element;
    std::string_view original;
    std::string_view ours;
    std::string_view reason;
};
constexpr std::array<WantedDifference, 1> kWantedDifferences = {{
    {"info/bluetooth_loss_40", "info_lines", "87%abled\nTime", "87%\nTime",
     "B89: above 18 % the original shows foreign memory; not copied"},
}};

const WantedDifference* wanted_difference(std::string_view state) {
    const auto* const found = std::find_if(kWantedDifferences.begin(), kWantedDifferences.end(),
                                           [&](const WantedDifference& wanted) { return wanted.state == state; });
    return found == kWantedDifferences.end() ? nullptr : found;
}

// The elements that the state expects, with our text instead of the original's. Everything else stays compared.
Json with_our_text(const Json& expected, const WantedDifference& wanted) {
    Json::List elements = expected.list();
    for (Json& element : elements) {
        if (element["id"].text() == wanted.element) {
            std::string text = element["text"].text();
            const std::size_t place = text.find(wanted.original);
            if (place != std::string::npos) {
                element.set("text", Json(text.replace(place, wanted.original.size(), wanted.ours)));
                return Json(std::move(elements));
            }
        }
    }
    throw std::runtime_error("the original has no such difference (any more): " + std::string(wanted.original));
}

Differences run_state(const Json& data, const std::string& name, Simulator& simulator, const Options& options) {
    const Json& state = data["states"][name];
    Thermostat thermostat(data["normal"]);
    screen::Screen screen(thermostat, options.corrections);
    lv_scr_load(screen.root());
    MainLoop main_loop(screen, thermostat);
    simulator.before_each_pass([&] { return main_loop.pass(); });
    simulator.run(kStartMs);
    thermostat.change(state["input"]);
    thermostat.forget_stored();

    Differences differences;
    Elements elements(data["elements"], screen.root(), differences);
    try {
        for (const Json& step : state["do"].list()) {
            touch(step, elements, simulator);
        }
        simulator.run(static_cast<std::uint32_t>(state["settle_ms"].whole()));
        elements.name_lists(screen.root());
        elements.name_schedule_rows(state["elements"]);
        const WantedDifference* wanted = wanted_difference(name);
        append(differences,
               check_elements(wanted == nullptr ? state["elements"] : with_our_text(state["elements"], *wanted),
                              elements));
        append(differences, check_styles(data["elements"], state["style_changes"], elements));
        append(differences, check_flags(data["elements"], elements));
        append(differences, check_stored(state, thermostat));
        if (state["input"].members().empty() && state["do"].list().empty()) {
            append(differences, check_resolved(data["elements"], elements));
        }
        if (options.pictures) {
            write_png(*options.pictures / state["picture"].text(), simulator.pixels(), kPanelSize);
        }
    } catch (const std::runtime_error& error) {
        differences.emplace_back(error.what());
    }
    simulator.before_each_pass({});
    simulator.clear();
    return differences;
}

int run_all(const Options& options) {
    const Json data = Json::read_file(options.data);
    if (options.pictures) {
        std::filesystem::create_directories(*options.pictures);
    }
    Simulator simulator;
    int good = 0;
    int total = 0;
    for (const auto& [name, state] : data["states"].members()) {
        if (!is_chosen(name, options.names)) {
            continue;
        }
        const Differences differences = run_state(data, name, simulator, options);
        ++total;
        good += differences.empty() ? 1 : 0;
        std::cout << (differences.empty() ? "ok    " : "DIFF  ") << name;
        if (!differences.empty()) {
            std::cout << "  " << differences.size() << " differences";
        } else if (const WantedDifference* wanted = wanted_difference(name)) {
            std::cout << "  except one wanted difference, " << wanted->reason;
        }
        std::cout << '\n';
        for (const std::string& difference : options.details ? differences : Differences()) {
            std::cout << "          " << difference << '\n';
        }
    }
    std::cout << good << " of " << total << " states agree\n";
    return good == total && total > 0 ? 0 : 1;
}

}  // namespace
}  // namespace ot3::screen_test

int main(int count, char** arguments) {
    try {
        return ot3::screen_test::run_all(ot3::screen_test::read_options(count, arguments));
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 2;
    }
}
