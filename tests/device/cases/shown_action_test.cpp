// What is being done now (spec 03d, 4.3 "Action"): page, screen and Home Assistant say the same, from the boiler's
// answers through the boiler part.
#include <doctest/doctest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

#include "cases/boiler_bench.h"
#include "cases/page_bench.h"
#include "ot3/mqtt_state.h"
#include "ot3/ot_data_id.h"
#include "ot3/screen/status_line.h"
#include "ot3/settings_requests.h"
#include "ot3/trouble.h"
#include "screen_part.h"
#include "settings_mapping.h"

namespace {

using ot3::device_test::BoilerBench;
using ot3::device_test::PageBench;
using ot3::settings::Id;

constexpr std::uint32_t kStepMs = 60'000;  // several answers to each question, and then a silence of 60 s
constexpr std::uint32_t kKernelMs = 3'600'000;

/// The text behind `"name":"` in a JSON text without white space; `null` is an empty one.
std::string text_of(const std::string& json, std::string_view name) {
    const std::string key = "\"" + std::string(name) + "\":";
    const std::size_t begin = json.find(key);
    REQUIRE(begin != std::string::npos);
    const std::size_t value = begin + key.size();
    if (json.compare(value, 4, "null") == 0) {
        return {};
    }
    REQUIRE(json[value] == '"');
    return json.substr(value + 1, json.find('"', value + 1) - value - 1);
}

/// The unit around a played boiler. Everything is asked for in the way of the application.
class Unit {
public:
    explicit Unit(BoilerBench& bench) : bench_(bench), page_(std::make_unique<PageBench>(bench.part)) {}

    void choose(std::string_view mode) {
        if (page_->values.get<Id::ChMode>() != mode) {
            REQUIRE(ot3::settings::set_heating_mode(page_->values, mode));
        }
        input_.orders = ot3::app::first_orders(ot3::app::control_settings(page_->values));
        input_.orders.room = {.raw_c = 28.0F, .valid = true};  // too warm, so that a boiler that can cool is asked to
        input_.orders.revision = ++revision_;
        bench_.part.tell(input_);
    }
    void go_on() {
        bench_.work_until(bench_.now_ms + kStepMs);
        bench_.catch_up();
    }

    void switch_hot_water_on() { REQUIRE(page_->values.set(Id::DhwMode, "water")); }

    [[nodiscard]] std::string on_page(std::string_view name = "c_action") const { return text_of(page_->live(), name); }
    /// With the trouble of the boiler, as Application::view().
    [[nodiscard]] std::string on_screen() const {
        const ot3::TroubleLine trouble =
            ot3::app::screen_trouble(bench_.part.state(), known_room(), {}, ot3::kNoOwnTrouble, bench_.now_ms);
        ot3::screen::View shown = view();
        shown.system.trouble = trouble.text();
        return std::string(ot3::screen::heating_status(shown).text.view());
    }
    [[nodiscard]] bool water_heats_on_screen() const { return view().water.is_heating; }
    [[nodiscard]] std::string at_home_assistant(std::string_view name = "action") const {
        const ot3::app::BoilerState state = bench_.part.state();
        ot3::mqtt::LiveValues live;
        live.boiler = state.model;
        live.boiler_lost = ot3::app::is_boiler_lost(state, bench_.now_ms);
        live.cooling_requested = state.requests.cooling;
        std::array<char, 8192> buffer{};
        const auto text = ot3::mqtt::write_state(ot3::mqtt::DeviceId(ot3::mqtt::MacAddress{}), page_->values, live,
                                                 false, {}, buffer);
        REQUIRE(text.has_value());
        return text_of(std::string(*text), name);
    }

private:
    /// A sensor error would hide the action.
    [[nodiscard]] static ot3::control::Orders known_room() {
        ot3::control::Orders orders;
        orders.room.ready = true;
        orders.room.valid = true;
        return orders;
    }
    [[nodiscard]] ot3::screen::View view() const {
        ot3::screen::View view = ot3::app::screen_view(page_->values, known_room(), {});
        ot3::app::show_boiler(view, page_->values, bench_.part.state(), bench_.now_ms);
        return view;
    }

    BoilerBench& bench_;
    std::unique_ptr<PageBench> page_;
    ot3::app::BoilerInput input_;
    std::uint32_t revision_ = 0;
};

// The boiler's half of the status, message 0, and what it can do, message 3
constexpr std::uint16_t kHeatingOn = 0x02;
constexpr std::uint16_t kHotWaterOn = 0x04;
constexpr std::uint16_t kFlame = 0x08;
constexpr std::uint16_t kCoolingOn = 0x10;
constexpr std::uint16_t kCanCool = 0x0500;  // and heat water

struct Row {
    const char* what;
    const char* mode;
    std::uint16_t configuration;
    std::uint16_t status;
    std::string_view action;
};
constexpr std::array kRows = {
    Row{"nothing", "heat", 0x0100, 0, "idle"},
    Row{"the pump runs on without a flame", "heat", 0x0100, kHeatingOn, "idle"},
    Row{"it heats", "heat", 0x0100, kHeatingOn | kFlame, "heating"},
    Row{"it heats, mode manual", "manual", 0x0100, kHeatingOn | kFlame, "heating"},
    Row{"the pump runs on, mode manual", "manual", 0x0100, kHeatingOn, "idle"},
    Row{"the flame is for the hot water", "heat", 0x0100, kFlame, "idle"},
    Row{"it tells cooling in the mode heat", "heat", kCanCool, kCoolingOn, "idle"},
    Row{"cooling is only asked for", "cool", kCanCool, 0, "cooling"},
    Row{"it cools", "cool", kCanCool, kCoolingOn, "cooling"},
    Row{"it cannot cool, so nobody asks for it", "cool", 0x0100, 0, "idle"},
    Row{"switched off, and it heats", "off", 0x0100, kHeatingOn | kFlame, "off"},
};

}  // namespace

TEST_CASE("page, screen and Home Assistant say the same about what is being done") {
    for (const Row& row : kRows) {
        CAPTURE(row.what);
        const auto play = [&row](BoilerBench& bench) {
            Unit unit(bench);
            bench.values[ot3::link::data_id::kBoilerConfiguration] = row.configuration;
            bench.values[ot3::link::data_id::kStatus] = row.status;
            unit.choose(row.mode);
            unit.go_on();
            CHECK(unit.on_page() == row.action);
            CHECK(unit.on_screen() == row.action);
            CHECK(unit.at_home_assistant() == row.action);
        };
        BoilerBench::run({}, play, kKernelMs);
    }
}

TEST_CASE("a boiler that has fallen silent: no action on the page and in Home Assistant, the error on the screen") {
    const auto play = [](BoilerBench& bench) {
        Unit unit(bench);
        bench.values[ot3::link::data_id::kStatus] = kHeatingOn | kFlame;
        unit.choose("heat");
        unit.go_on();
        REQUIRE(unit.on_page() == "heating");
        bench.is_silent = true;
        unit.go_on();
        unit.go_on();
        CHECK(unit.on_page().empty());
        CHECK(unit.at_home_assistant().empty());
        CHECK(unit.on_screen() == "OT conn loss");
        bench.is_silent = false;
        unit.go_on();
        CHECK(unit.on_page() == "heating");
        CHECK(unit.at_home_assistant() == "heating");
        CHECK(unit.on_screen() == "heating");
        bench.is_silent = true;
        unit.go_on();
        unit.go_on();
        unit.choose("off");
        CHECK(unit.on_page() == "off");
        CHECK(unit.at_home_assistant() == "off");
    };
    BoilerBench::run({}, play, kKernelMs);
}

TEST_CASE("before the first answer nothing is being done, and that is no loss yet") {
    const auto play = [](BoilerBench& bench) {
        Unit unit(bench);
        unit.switch_hot_water_on();
        unit.choose("heat");
        CHECK(unit.on_page() == "idle");
        CHECK(unit.at_home_assistant() == "idle");
        CHECK(unit.on_screen() == "idle");
        CHECK(unit.on_page("w_action") == "idle");
        CHECK(unit.at_home_assistant("DHWAction") == "idle");
        CHECK_FALSE(unit.water_heats_on_screen());
    };
    BoilerBench::run({}, play, kKernelMs);
}

TEST_CASE("the hot water of a boiler that falls silent and comes back") {
    const auto play = [](BoilerBench& bench) {
        Unit unit(bench);
        bench.values[ot3::link::data_id::kStatus] = kHotWaterOn | kFlame;
        unit.switch_hot_water_on();
        unit.choose("heat");
        for (const bool is_silent : {false, true, false}) {
            CAPTURE(is_silent);
            bench.is_silent = is_silent;
            unit.go_on();
            unit.go_on();
            const std::string_view action = is_silent ? "" : "heating";
            CHECK(unit.on_page("w_action") == action);
            CHECK(unit.at_home_assistant("DHWAction") == action);
            CHECK(unit.water_heats_on_screen() == !is_silent);
        }
    };
    BoilerBench::run({}, play, kKernelMs);
}
