#include "scenario.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <sstream>

#include "parse.h"

namespace ot3::sim {

namespace {

// Order as in Knob. Defaults of the settings: spec 01, section 6; mode and hot-water profile are those of a used
// thermostat.
constexpr std::array<KnobInfo, kKnobCount> kKnobs{{
    {"mode", 1, 0, 3},
    {"algorithm", 0, 0, 3},
    {"target_c", 21, 5, 30},
    {"kp", 30, 0, 100},
    {"ki", 0.01, 0, 1},
    {"band_top_k", 0.15, -2, 2},
    {"band_bottom_k", -0.15, -2, 2},
    {"curve_offset_c", 54, 0, 100},
    {"curve_slope", -1.2, -10, 0},
    {"room_filter", 0.00833, 0, 2},
    {"ch_min_c", 0, 0, 90},
    {"ch_max_c", 0, 0, 90},
    {"pid_floor_c", 0, 0, 60},
    {"manual_c", 50, 0, 90},
    {"heat_on_failure", 0, 0, 1},
    {"failure_c", 45, 0, 80},
    {"room_source", 0, 0, 3},
    {"outside_source", 6, 0, 6},
    {"hot_water", 1, 0, 1},
    {"hot_water_c", 60, 30, 65},
    {"legionella", 0, 0, 1},
    {"legionella_weekday", 0, 0, 6},
    {"schedule", 0, 0, 2},
    {"hold_c", 16, 5, 30},
    {"hold_minutes", 0, 0, 129600},
    {"burner_protection", 0, 0, 3},
    {"sensor_fallback", 0, 0, 1},
    {"room_start_c", 20, -20, 40},
    {"loss_w_per_k", 130, 40, 600},
    {"window", 0, 0, 1},
    {"outside_mean_c", 5, -30, 40},
    {"outside_swing_k", 4, 0, 15},
    {"outside_drift_k", 3, 0, 10},
    {"tap_minutes", 0, 0, 120},
    {"builtin_warmer_k", 0, -20, 5},
    {"builtin_fault", 0, 0, 5},
    {"external_fault", 0, 0, 5},
    {"pushed_fault", 0, 0, 6},
    {"ble_fault", 0, 0, 5},
    {"outside_push_fault", 0, 0, 6},
    {"weather_fault", 0, 0, 5},
    {"push_period_s", 60, 5, 1200},
    {"push_loss_percent", 0, 0, 100},
    {"boiler_simple", 0, 0, 1},
    {"boiler_outside", 0, 0, 3},
    {"boiler_fault", 0, 0, 1},
    {"boiler_max_c", 80, 30, 90},
    {"boiler_upper_c", 80, 30, 90},
    {"boiler_tank", 0, 0, 1},
    {"boiler_forgets", 0, 0, 1},
    {"boiler_lowest_kw", 5, 1, 20},
    {"boiler_wait_s", 180, 0, 1800},
    {"boiler_lowest_c", 30, 20, 60},
    {"boiler_hot_lowest_c", 35, 0, 255},
    {"boiler_hot_highest_c", 65, 0, 255},
    {"answer_ms", 200, 20, 950},
    {"line", 0, 0, 3},
    {"stm32_silent", 0, 0, 1},
    {"restart_s", 0, 0, 3600},
    {"power_cut_s", 0, 0, 86400},
    {"network", 1, 0, 1},
    {"clock_error_s", 0, -31536000, 31536000},
    {"one_clock", 0, 0, 1},
    {"tick_ms", 100, 10, 1000},
}};

bool parse_seconds(std::string_view text, std::int64_t& milliseconds) {
    double seconds = 0.0;
    constexpr double kLongestS = 1e9;
    if (!parse(text, seconds) || !(seconds >= 0.0 && seconds <= kLongestS)) {
        return false;
    }
    milliseconds = std::llround(seconds * static_cast<double>(kSecondMs));
    return true;
}

std::vector<std::string> words_of(std::string_view line) {
    std::istringstream stream{std::string{line.substr(0, line.find('#'))}};
    return {std::istream_iterator<std::string>{stream}, std::istream_iterator<std::string>{}};
}

bool take_event(const std::vector<std::string>& words, Scenario& scenario) {
    constexpr std::size_t kWords = 4;
    std::int64_t at_ms = 0;
    double value = 0.0;
    if (words.size() != kWords || !parse_seconds(words[1], at_ms) || !parse(words[3], value)) {
        return false;
    }
    const std::optional<Knob> knob = knob_by_name(words[2]);
    if (!knob || !(value >= info(*knob).lowest && value <= info(*knob).highest)) {
        return false;
    }
    scenario.at(at_ms, *knob, value);
    return true;
}

bool take_line(const std::vector<std::string>& words, Scenario& scenario) {
    if (words[0] == "at") {
        return take_event(words, scenario);
    }
    if (words.size() != 2) {
        return false;
    }
    if (words[0] == "seed") {
        return parse(words[1], scenario.seed);
    }
    if (words[0] == "duration") {
        return parse_seconds(words[1], scenario.duration_ms);
    }
    if (words[0] == "start") {
        return parse(words[1], scenario.start_unix_s);
    }
    return words[0] == "counter" && parse(words[1], scenario.counter_start_ms);
}

std::string number_text(double value) {
    constexpr std::size_t kLongest = 32;
    std::array<char, kLongest> text{};
    const auto result = std::to_chars(text.data(), text.data() + text.size(), value);  // shortest exact form
    return {text.data(), result.ptr};
}

std::string seconds_text(std::int64_t milliseconds) {
    return number_text(static_cast<double>(milliseconds) / static_cast<double>(kSecondMs));
}

}  // namespace

std::optional<Knob> knob_by_name(std::string_view name) {
    const auto* found =
        std::ranges::find_if(kKnobs, [name](const KnobInfo& candidate) { return candidate.name == name; });
    if (found == kKnobs.end()) {
        return std::nullopt;
    }
    return static_cast<Knob>(std::distance(kKnobs.begin(), found));
}

const KnobInfo& info(Knob knob) {
    return kKnobs.at(static_cast<std::size_t>(knob));
}

Knobs::Knobs() {
    std::ranges::transform(kKnobs, values_.begin(), [](const KnobInfo& knob) { return knob.start; });
}

Scenario& Scenario::at(std::int64_t at_ms, Knob knob, double value) {
    const auto later = std::ranges::upper_bound(events, at_ms, {}, &Event::at_ms);
    events.insert(later, Event{.at_ms = at_ms, .knob = knob, .value = value});
    return *this;
}

std::string to_text(const Scenario& scenario) {
    std::string text = "seed " + std::to_string(scenario.seed) + "\n";
    text += "duration " + seconds_text(scenario.duration_ms) + "\n";
    text += "start " + std::to_string(scenario.start_unix_s) + "\n";
    text += "counter " + std::to_string(scenario.counter_start_ms) + "\n";
    for (const Event& event : scenario.events) {
        text += "at " + seconds_text(event.at_ms) + " " + std::string{info(event.knob).name} + " " +
                number_text(event.value) + "\n";
    }
    return text;
}

ScenarioOrError scenario_from_text(std::string_view text) {
    Scenario scenario;
    std::istringstream lines{std::string{text}};
    std::string line;
    for (int number = 1; std::getline(lines, line); ++number) {
        const std::vector<std::string> words = words_of(line);
        if (!words.empty() && !take_line(words, scenario)) {
            return {.scenario = std::nullopt, .error = "line " + std::to_string(number) + ": " + line};
        }
    }
    return {.scenario = scenario, .error = {}};
}

}  // namespace ot3::sim
