// The serial console: typed characters, commands, and what they do in the main loop.
#include "console.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "cases/apart.h"
#include "cases/unit_bench.h"
#include "line_editor.h"
#include "ot3/board/console_port.h"
#include "ot3/board/time.h"
#include "sim/board.h"
#include "sim/kernel.h"
#include "sim/trace.h"

namespace {

using ot3::app::Console;
using ot3::app::LineEditor;
using ot3::network::HybridAction;
using ot3::network::Reset;
using ot3::settings::Id;

bool contains(const std::string& text, const std::string& part) {
    return text.find(part) != std::string::npos;
}

/// The rest of the unit: only keeps what it was asked for.
class UnitStandIn final : public ot3::network::MainLoop {
public:
    explicit UnitStandIn(ot3::settings::Settings& values) : values_(values) {}

    [[nodiscard]] ot3::settings::Settings& settings() override { return values_; }
    void set_room_setpoint(float /*value_c*/) override {}
    [[nodiscard]] ot3::control::SettingsPass& sensors() override { return room_.sensors(); }
    void ask_display(ot3::network::DisplayWish /*wish*/) override {}
    void restart(std::uint32_t /*after_ms*/) override { ++restarts; }
    void reset(Reset what) override { resets.push_back(what); }
    [[nodiscard]] std::uint32_t now_ms() override { return 0; }
    void read(ot3::network::Readings& target) override {
        target.hybrid.result.trim_k = 1.25F;
        target.hybrid.figures = {.starts = 3, .burn_minutes = 40, .mean_burn_s = 812.5F};
        target.hybrid.abilities = &abilities_;
        target.bluetooth = {
            .signal_dbm = -71,
            .battery_mv = 2'950,
            .battery_percent = battery_percent,
            .loss = "33% (2 / 1)",
            .repeats_itself = false,
        };
        target.bluetooth_scan = {.running = true, .found = found};
    }
    [[nodiscard]] bool set_integral(float value) override {
        integral = value;
        return true;
    }
    [[nodiscard]] ot3::settings::Refusal hold(const ot3::schedule::HoldRequest& /*wanted*/) override {
        return ot3::settings::Refusal::NoHold;
    }
    [[nodiscard]] bool answer_own_settings(bool /*reset*/) override { return false; }
    [[nodiscard]] bool act_on_hybrid(HybridAction action) override {
        actions.push_back(action);
        return action != HybridAction::Calibrate;
    }
    [[nodiscard]] bool own_settings_are_stored() override { return true; }
    [[nodiscard]] bool start_bluetooth_scan() override { return false; }
    void read(ot3::mqtt::LiveValues& /*target*/) override {}
    void take_integral_message(std::string_view /*text*/) override {}
    [[nodiscard]] std::string_view integral_to_send(std::span<char> /*buffer*/) override { return {}; }
    [[nodiscard]] std::span<const ot3::link::TrafficEntry> traffic_log() override { return {}; }
    void drop_traffic_log(std::size_t /*entries*/) override {}
    void burner_sensors_are_gone() override {}

    int restarts = 0;
    std::vector<Reset> resets;
    std::vector<HybridAction> actions;
    std::optional<float> integral;
    std::vector<ot3::sensors::FoundThermometer> found;
    std::optional<std::uint8_t> battery_percent = 77;

private:
    ot3::settings::Settings& values_;
    ot3::RoomSide room_{ot3::firmware_deviations()};
    ot3::link::CapabilityMap abilities_{true};
};

struct Rig {
    ot3::settings::Settings values;
    ot3::app::SettingsPart settings{values, {}};
    ot3::network::Network network;
    UnitStandIn unit{values};
    Console console{unit, network, settings};
    std::uint32_t now_ms = 0;

    /// What the console answers to these characters.
    std::string type(const std::string& characters) {
        ot3::sim::ConsoleText& text = ot3::sim::Board::current().console();
        text.shown.clear();
        text.typed = characters;
        while (!text.typed.empty()) {
            console.pass(now_ms);
        }
        return text.shown;
    }
    bool answers(const std::string& line, const std::string& answer) { return contains(type(line + "\r\n"), answer); }
};

void run(ot3::sim::Trace& trace, const std::function<void(Rig&)>& body, bool waits_for_typing = false) {
    ot3::sim::Kernel kernel(trace);
    ot3::sim::Board board(kernel);
    board.console().waits_for_typing = waits_for_typing;
    bool finished = false;
    kernel.start_main([&] {
        static std::optional<Rig> rig;  // too large for the stack of a simulated task
        rig.emplace();
        rig->console.start();
        body(*rig);
        rig.reset();
        finished = true;
        kernel.end_task();
    });
    kernel.run_until(10'000);
    CHECK(finished);
}

void run(const std::function<void(Rig&)>& body) {
    ot3::sim::Trace trace;
    run(trace, body);
}

/// The events and the echo of a typed text.
std::pair<std::vector<LineEditor::Event>, std::string> edit(LineEditor& editor, const std::string& typed) {
    std::vector<LineEditor::Event> events;
    std::string echo;
    for (const char character : typed) {
        const LineEditor::Step step = editor.take(character);
        echo += step.echo;
        if (step.event != LineEditor::Event::None) {
            events.push_back(step.event);
        }
    }
    return {events, echo};
}

}  // namespace

TEST_CASE("console: a line has echo and backspace, and CR LF ends it once") {
    using Events = std::vector<LineEditor::Event>;
    LineEditor editor;
    CHECK(edit(editor, "\x7Fhelq\bp\x1B\r") == std::pair(Events{LineEditor::Event::Line}, std::string("helq\b \bp\n")));
    CHECK(editor.text() == "help");
    CHECK(edit(editor, "\n") == std::pair(Events{}, std::string()));
    CHECK_FALSE(editor.is_typing());
    CHECK(edit(editor, "ip").first.empty());
    CHECK(editor.is_typing());
    CHECK(editor.text() == "ip");
    CHECK(edit(editor, "\n\n\n").first == Events{LineEditor::Event::Line});

    const std::string longest(LineEditor::kLongestLine, 'a');
    CHECK(edit(editor, longest + "\n").first == Events{LineEditor::Event::Line});
    CHECK(editor.text() == longest);
    CHECK(edit(editor, longest + "b\n").first == Events{LineEditor::Event::TooLong});
    CHECK(edit(editor, "ip\n").first == Events{LineEditor::Event::Line});
    CHECK(editor.text() == "ip");
}

TEST_CASE("console: settings by key, checked like a backup; passwords are not shown") {
    run([](Rig& rig) {
        CHECK(rig.answers("prefs set pidKp 15.5", "Stored: pidKp"));
        CHECK(rig.values.get<Id::PidKp>() == 15.5F);
        rig.values.set<Id::WebAuthEn>(true);
        CHECK(rig.answers("prefs set webAuthEn false", "Stored: webAuthEn"));
        CHECK_FALSE(rig.values.get<Id::WebAuthEn>());
        CHECK(rig.answers("prefs set mqttPass se\"cret\\", "Stored: mqttPass"));
        CHECK(rig.values.get<Id::MqttPass>() == "se\"cret\\");
        for (const std::string wrong :
             {"pidKp 1e39", "pidKp warm", "webAuthEn maybe", "tempSource 1.5", "roomTempFilter 2"}) {
            CAPTURE(wrong);
            CHECK(rig.answers("prefs set " + wrong, "Not taken: "));
        }
        rig.values.set<Id::RoomSp>(21.0F);
        CHECK(rig.answers("prefs set RoomSpMax 18", "Stored: RoomSpMax"));
        CHECK(rig.values.get<Id::RoomSp>() == 18.0F);  // the target follows its limits
        CHECK(rig.answers("prefs set RoomSpMax 31", "Not taken: RoomSpMax"));
        CHECK(rig.values.get<Id::RoomSpMax>() == 18);
        CHECK(rig.answers("prefs set RoomSpMax 30", "Stored: RoomSpMax"));
        CHECK(rig.values.get<Id::RoomSpMax>() == 30);
        for (const std::string too_high : {"1000", "30.05"}) {
            CAPTURE(too_high);
            CHECK(rig.answers("prefs set roomSp " + too_high, "Not taken: roomSp"));
            CHECK(rig.values.get<Id::RoomSp>() == 18.0F);
        }
        CHECK(rig.answers("prefs set roomSp 30", "Stored: roomSp"));
        CHECK(rig.values.get<Id::RoomSp>() == 30.0F);
        CHECK(rig.answers("prefs set nothing 1", "There is no setting nothing"));
        CHECK(rig.answers("prefs set mqttUser \"John Doe\"", "Usage: prefs set <key> <value>"));
        CHECK(rig.answers("4 show", "pidKp = 15.5\n"));
        CHECK(rig.answers("4 set pidKp 16", "Stored: pidKp"));
        CHECK(rig.values.get<Id::PidKp>() == 16.0F);
        CHECK(rig.answers("4", "Usage: prefs show | reset | set <key> <value>"));
        const std::string all = rig.type("prefs show\n");
        CHECK(contains(all, "mqttPass = (not shown)\n"));
        CHECK(contains(all, "webAuthEn = false\n"));
        CHECK_FALSE(contains(all, "cret"));
        CHECK(rig.answers("mqtt 10.0.0.2 me pw", "Stored: mqttPass"));
        CHECK(rig.values.get<Id::MqttIp>() == "10.0.0.2");
        CHECK(rig.answers("6 my secret", "Usage: 6"));
        CHECK(rig.values.get<Id::MqttPass>() == "pw");
    });
}

TEST_CASE("console: a forgotten Wi-Fi password stores nothing (B143)") {
    run([](Rig& rig) {
        for (const std::string wrong : {"wifi", "wifi set", "wifi set MyNet", "wifi scan now", "wifi reset now",
                                        "wifi set My Net pw", "j", "j MyNet", "j set MyNet"}) {
            CAPTURE(wrong);
            CHECK(rig.answers(wrong, "Usage: "));
        }
        CHECK(rig.unit.restarts == 0);
        CHECK(rig.unit.resets.empty());
        // Understood, but the network of this unit was never started, so nothing can be stored. When it can: next case.
        for (const std::string right :
             {"wifi set MyNet pw", "wifi MyNet pw", "j MyNet pw", "wifi set set pw", "j set MyNet pw"}) {
            CAPTURE(right);
            CHECK(rig.answers(right, "Not saved, please try again"));
        }
        CHECK(rig.unit.restarts == 0);
        CHECK(rig.answers("wifi reset", "Restarting"));
        CHECK(rig.answers("8", "Restarting"));
        CHECK(rig.answers("j reset", "Restarting"));
        CHECK(rig.answers("4 reset", "Restarting"));
        CHECK(rig.unit.resets == std::vector{Reset::Wifi, Reset::Settings, Reset::Wifi, Reset::Settings});
        CHECK(rig.answers("3", "Restarting"));
        CHECK(rig.unit.restarts == 1);
    });
}

TEST_CASE("console: a new Wi-Fi network leads to a restart only when it is stored") {
    for (const bool can_be_stored : {true, false}) {
        CAPTURE(can_be_stored);
        ot3::device_test::apart([&] {
            ot3::sim::Trace trace;
            run(trace, [&](Rig& rig) {
                if (!can_be_stored) {
                    ot3::sim::Board::current().wifi().stores = false;
                }
                const auto bench = std::make_unique<ot3::device_test::UnitBench>();
                bench->start();
                bench->network.start(bench->side);
                Console console(bench->side.main_loop(), bench->network, bench->settings);
                console.start();
                ot3::sim::ConsoleText& text = ot3::sim::Board::current().console();
                text.typed = "wifi set MyNet pw\n";
                constexpr std::uint32_t kLongestMs = 5'000;
                constexpr std::uint32_t kPassMs = 50;
                while (ot3::board::now_ms() < kLongestMs) {
                    bench->network.pass();
                    console.pass(ot3::board::now_ms());
                    ot3::board::wait_ms(kPassMs);
                }
                CHECK(contains(text.shown, "Stored. Restarting") == can_be_stored);
                CHECK(contains(text.shown, "Not saved, please try again") != can_be_stored);
                CHECK(bench->restart.is_due(ot3::board::now_ms()) == can_be_stored);
                CHECK(rig.unit.restarts == 0);
            });
        });
    }
}

TEST_CASE("console: heating, sleep and the actions of Hybrid") {
    run([](Rig& rig) {
        CHECK(rig.answers("ch setpoint 45", "Usage: "));  // only in the mode manual
        CHECK(rig.answers("ch mode warm", "Usage: "));
        CHECK(rig.answers("9 manual", "Stored: chMode"));
        CHECK(rig.answers("ch setpoint 45", "Stored: manualSetpoint"));
        CHECK(rig.values.get<Id::ManualSetpoint>() == 45.0F);
        CHECK(rig.answers("e 60", "Stored: chLimit"));
        CHECK(rig.answers("h 38", "Stored: chMin"));
        CHECK(rig.values.get<Id::ChLimit>() == 60.0F);
        CHECK(rig.values.get<Id::ChMin>() == 38.0F);
        CHECK(rig.answers("interror 80.5", "Usage: "));
        CHECK_FALSE(rig.unit.integral.has_value());
        CHECK(rig.answers("interror 40", "Taken"));
        CHECK(rig.unit.integral == 40.0F);
        CHECK(rig.answers("sleep off", "No light sleep"));
        CHECK(rig.values.get<Id::SleepDisable>());
        CHECK(rig.answers("sleep enable", "Light sleep is allowed"));
        CHECK_FALSE(rig.values.get<Id::SleepDisable>());
        CHECK(rig.answers("d 1", "Stored: otPrint"));
        CHECK(rig.values.get<Id::OtPrint>());
        CHECK(rig.answers("algo calibrate", "Not possible now"));
        CHECK(rig.answers("algo legionella", "Done"));
        CHECK(rig.answers("algo", "ff+trim | idle | ff=nan trim=1.25 tset=10.0 dm=0"));
        CHECK(rig.answers("algo cap", "28:"));
        CHECK(rig.answers("algo kpi", "mean burn, s: 812.5"));
        CHECK(rig.answers("algo kpi", "mean error of the room, K: not known"));
        CHECK(rig.answers("algo kpi now", "Usage: "));
        CHECK(rig.answers("algo faster", "Usage: "));
        CHECK(rig.unit.actions == std::vector{HybridAction::Calibrate, HybridAction::HeatWater});
        CHECK(rig.answers("ble scan", "cannot start"));
        CHECK(rig.answers("wifi scan", "cannot start"));
        CHECK(rig.answers("ip", "not connected"));
        CHECK(
            rig.answers("mac", "MAC: 02:00:00:00:00:01\nnvs: 217 of 504 entries used\nnvs1: 3 of 504 entries used\n"));
        CHECK(rig.answers("l now", "Usage: "));
        ot3::sim::Board::current().break_flash(ot3::sim::FlashFault::OwnArea);
        CHECK(rig.answers("l", "nvs1: cannot be read"));
        CHECK(rig.answers("open sesame", "Unknown command"));
        CHECK(rig.answers("help", "3, reboot"));
    });
}

TEST_CASE("console: ble debug shows the chosen thermometer and what the search has found") {
    run([](Rig& rig) {
        const std::string rest = "\nsignal: -71 dBm, battery: 77 %, lost: 33% (2 / 1)\nsearch: running\n";
        CHECK(rig.answers("k", "thermometer: none chosen" + rest));
        REQUIRE(rig.values.set(Id::BleSensorAddr, "a4:c1:38:12:34:56"));
        const ot3::sensors::BleAddress other = {0xA4, 0xC1, 0x38, 0x12, 0x34, 0x57};
        rig.unit.found.push_back({.address = other, .values = {.temperature_c = -2.5F}, .rssi_dbm = -60});
        rig.unit.found.push_back({.address = other, .values = {}, .rssi_dbm = -80, .is_connectable = true});
        CHECK(rig.answers("ble debug", "thermometer: a4:c1:38:12:34:56" + rest +
                                           "found: a4:c1:38:12:34:57, -2.5 degrees, -60 dBm\n"
                                           "found: a4:c1:38:12:34:57, read over a connection, -80 dBm\n"));
        CHECK(rig.answers("ble debug on", "Usage: "));
        rig.unit.battery_percent.reset();  // a thermometer that does not tell it (F12)
        CHECK(rig.answers("ble debug", "signal: -71 dBm, battery: --, lost: 33% (2 / 1)\n"));
    });
}

TEST_CASE("console: what was typed stands behind a log line once more, and typing keeps the unit awake for 60 s") {
    ot3::sim::Trace trace;
    run(trace, [](Rig& rig) {
        const auto locks = [&](std::uint32_t now_ms) {
            rig.now_ms = now_ms;
            rig.console.pass(now_ms);
        };
        locks(9'999);
        CHECK(rig.type("pre") == "pre");
        ot3::sim::ConsoleText& text = ot3::sim::Board::current().console();
        text.shown.clear();
        ++text.log_lines;
        rig.console.pass(rig.now_ms);
        CHECK(text.shown == "pre");
        rig.console.pass(rig.now_ms);
        CHECK(text.shown == "pre");
        locks(69'998);
        ot3::sim::Board::current().kernel().record("still awake");
        locks(69'999);
    });
    CHECK(trace.count("esp_pm_lock_acquire") == 1);
    REQUIRE(trace.count("esp_pm_lock_release") == 1);
    const std::vector<std::string>& lines = trace.lines();
    const auto awake =
        std::ranges::find_if(lines, [](const std::string& line) { return contains(line, "still awake"); });
    const auto released =
        std::ranges::find_if(lines, [](const std::string& line) { return contains(line, "esp_pm_lock_release"); });
    CHECK(awake < released);
}

TEST_CASE("console: if reading could wait for typed text, the main loop goes on without it, and output still works") {
    ot3::sim::Trace trace;
    run(
        trace,
        [](Rig& rig) {
            ot3::sim::ConsoleText& text = ot3::sim::Board::current().console();
            for (; rig.now_ms <= 10'000; rig.now_ms += 100) {
                rig.console.pass(rig.now_ms);  // comes back each time
            }
            text.typed = "help\n";
            rig.console.pass(rig.now_ms);
            CHECK(text.typed == "help\n");
            CHECK(text.shown.empty());
            ot3::board::ConsolePort::write("shown");
            CHECK(text.shown == "shown");
        },
        true);
    CHECK(trace.count("esp_pm_lock_release") == 1);  // the unit may sleep after the start as always
}
