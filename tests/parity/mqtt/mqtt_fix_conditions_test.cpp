// Decision 0006 for the messages: the original and a version with fixes get the same random input. They may only differ
// where a fix acts, and only once its condition has been true.
#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <bitset>
#include <cstdint>
#include <random>
#include <string>
#include <string_view>
#include <vector>

#include "mqtt_bench.h"
#include "mqtt_kept.h"
#include "mqtt_versions.h"

namespace {

using namespace ot3;
using ot3::test::Deeds;
using ot3::test::Fix;
using ot3::test::Fixes;
using ot3::test::has;
using ot3::test::kFixes;
using ot3::test::Kind;
using ot3::test::kKinds;
using ot3::test::Version;
using settings::Id;

/// What has happened in a run, as the conditions of the fixes need it.
struct History : ot3::test::Causes {
    bool bluetooth_chosen = false;
    bool modulation_outside = false;
    bool schedule_changed = false;
    bool schedule_unheard = false;  ///< sent to new topics while the original listens to the old one
    bool setpoint_outside = false;
    bool kept_command = false;  ///< the broker had kept a command, no temperature
    bool refused = false;       ///< the library did not take messages
    bool boiler_lost = false;   ///< now
    bool short_word = false;    ///< in the log of this pass
};

/// Whether this fix may be the reason of a difference of this kind. What the fixes of the announcements and of the
/// availability may change is in mqtt_kept.h.
bool explains(Fix fix, Kind kind, const History& history) {
    // A command that only one version takes also moves the times: a changed setting sends everything at once.
    const bool follows_a_setting = kind != Kind::Orders && kind != Kind::Subscriptions && kind != Kind::Schedule;
    switch (fix) {
        case Fix::B49:
            return history.bluetooth_chosen && follows_a_setting;
        case Fix::B56:
            return history.modulation_outside && follows_a_setting;
        case Fix::B60:
            return history.setpoint_outside && follows_a_setting;
        case Fix::B50:
        case Fix::B51:
        case Fix::B53:
        case Fix::B54:
        case Fix::B59:
        case Fix::B61:
        case Fix::B172:
        case Fix::F09:
        case Fix::D65:
        case Fix::Link:
        case Fix::Weather:
        case Fix::F04:
            return false;
        case Fix::B55:
            return kind == Kind::State && history.boiler_lost;
        case Fix::B57:
            return kind == Kind::Schedule && (history.schedule_changed || history.refused);
        case Fix::B141:
            return (kind == Kind::Orders && history.topics_changed) ||
                   (kind != Kind::Subscriptions && history.schedule_unheard);
        case Fix::B183:
            return history.kept_command;  // a command can change every setting, and with it every message
        case Fix::B81:
            return kind == Kind::Log && history.short_word;
    }
    return false;
}

/// Whether one of these fixes changes when or how messages of this kind are sent.
bool moves_messages(const Fixes& fixes, Kind kind) {
    if (kind == Kind::Availability) {
        return has(fixes, Fix::B50) || has(fixes, Fix::B51) || has(fixes, Fix::B59);
    }
    return kind == Kind::Discovery &&
           (has(fixes, Fix::B51) || has(fixes, Fix::B53) || has(fixes, Fix::B54) || has(fixes, Fix::B61) ||
            has(fixes, Fix::B172) || has(fixes, Fix::F09) || has(fixes, Fix::D65) || has(fixes, Fix::Link) ||
            has(fixes, Fix::Weather) || has(fixes, Fix::F04));
}

/// A house that gives two versions the same input.
class Run {
public:
    Run(const Fixes& fixes, std::uint32_t seed) : fixes_(fixes), fixed_(fixes), random_(seed) {
        live_ = ot3::test::live_after_start();
        ot3::test::set_boiler_values(live_);
        both([](Version& version) {
            version.settings().set<Id::OtMqttOut>(std::uint8_t{1});
            REQUIRE(version.settings().set(Id::BleSensorAddr, std::string_view("a4:c1:38:01:02:03")));
            version.connect();
        });
    }

    /// Returns the kinds in which the versions differed at some time.
    std::bitset<kKinds> pass_many(int count) {
        for (int i = 0; i < count; ++i) {
            if (one_of(4) == 0) {
                event();
            }
            pass();
        }
        return differed_;
    }

private:
    template <typename Change>
    void both(const Change& change) {
        change(original_);
        change(fixed_);
    }
    std::size_t one_of(std::size_t count) { return random_() % count; }

    void event() {
        switch (one_of(8)) {
            case 0:
                return change_connection();
            case 1:
                return change_boiler();
            case 2:
                return change_sources();
            case 3:
                return change_directly();
            case 4:
                accepts_ = one_of(3) != 0;
                history_.refused = history_.refused || !accepts_;
                return both([this](Version& version) { version.accept(accepts_); });
            default:
                return send_command();
        }
    }

    void change_connection() {
        connected_ = !connected_ || one_of(3) != 0;
        both([this](Version& version) {
            version.disconnect();
            if (connected_) {
                version.connect();
            }
        });
    }
    void change_boiler() {
        constexpr std::array<std::uint8_t, 4> kLimits = {0, 55, 75, 90};
        live_.boiler_lost = one_of(3) == 0;
        live_.boiler.cooling_supported = one_of(3) == 0;
        history_.cooling_changed = true;
        if (one_of(2) == 0) {
            live_.boiler.ch_upper_c = kLimits.at(one_of(kLimits.size()));
            live_.boiler.max_ch_setpoint_c = kLimits.at(one_of(kLimits.size()));
            history_.limits_changed = true;
        }
    }
    void change_sources() {
        live_.pushed_room = {
            .selected = one_of(2) == 0, .connected = one_of(2) == 0, .temperature_c = 20.5F, .last_seen_s = 1};
        live_.pushed_outside = {
            .selected = one_of(2) == 0, .connected = one_of(2) == 0, .temperature_c = 3.5F, .last_seen_s = 2};
    }
    void change_directly() {
        const std::size_t choice = one_of(5);
        const bool value = one_of(2) == 0;
        live_.curve_outside = static_cast<ot3::control::CurveOutside::Origin>(one_of(4));
        both([choice, value, this](Version& version) {
            if (choice == 0) {
                history_.topics_changed =
                    history_.topics_changed || version.settings().get<Id::MqttIdTopics>() != value;
                version.settings().set<Id::MqttIdTopics>(value);
            } else if (choice == 1) {
                version.settings().set<Id::HaStatePeriod>(value ? 2U : 5U);
            } else if (choice == 2) {
                version.settings().set<Id::DispOffTout>(value ? 0 : 30);
            } else if (choice == 3) {
                version.settings().set<Id::HeatingAlgo>(value ? std::uint8_t{1} : std::uint8_t{0});
                version.settings().set<Id::OutTempSrc>(std::uint8_t{3});
            } else {
                version.settings().set<Id::ChLimit>(value ? 56.0F : 0.0F);
            }
        });
    }
    void send_command() {
        struct Command {
            const char* name;
            const char* payload;
            bool History::* condition = nullptr;
        };
        static constexpr std::array kCommands = {
            Command{"mode", "heat"},
            Command{"mode", "off"},
            Command{"mode", "cool"},
            Command{"mode_manual", "heat"},
            Command{"targetTemperature", "19.5"},
            Command{"targetTemperature", "99", &History::setpoint_outside},
            Command{"targetTemperature_manual", "50"},
            Command{"targetTemperature_manual", "5", &History::setpoint_outside},
            Command{"targetTemperature_manual", "56", &History::setpoint_outside},
            Command{"DHWMode", "off"},
            Command{"DHWSetpoint", "48"},
            Command{"DHWSetpoint", "20", &History::setpoint_outside},
            Command{"tempSource", "MQTT"},
            Command{"temperature", "20.5"},
            Command{"outside_temperature", "3.5"},
            Command{"btnDisplayOn", ""},
            Command{"tempSource", "Bluetooth", &History::bluetooth_chosen},
            Command{"max_modulation", "60"},
            Command{"max_modulation", "300", &History::modulation_outside},
            Command{"chmax", "200"},
            Command{"schedule", R"({"skd_en":true})"},
            Command{"schedule", R"({"skd_en":false})"},
            Command{"schedule", R"({"skd":{"mo":[]}})", &History::schedule_changed},
            Command{"schedule", R"({"skd":{"tu":[]}})", &History::schedule_changed},
            Command{"config", R"({"chMin":37})"},
            Command{"config", R"({"chMin":)"},
        };
        const Command& command = kCommands.at(one_of(kCommands.size()));
        if (std::string_view(command.name) == "schedule" && !original_.settings().get<Id::MqttIdTopics>()) {
            history_.schedule_unheard = true;
        }
        if (command.condition != nullptr) {
            history_.*command.condition = true;
        }
        const bool is_kept = one_of(8) == 0;
        const bool is_temperature = std::string_view(command.name).ends_with("temperature");
        history_.kept_command = history_.kept_command || (is_kept && !is_temperature);
        both([&](Version& version) { version.command(command.name, command.payload, live_.boiler, is_kept); });
    }

    void pass() {
        now_ms_ += mqtt::kPassMs;
        live_.uptime_s = now_ms_ / 1000;
        const link::TrafficEntry entry{
            .time_ms = now_ms_, .word = one_of(2) == 0 ? 0x300U : 0x80190000U, .from_boiler = false};
        history_.short_word = entry.word == 0x300U;
        history_.boiler_lost = live_.boiler_lost;
        history_.cool_without_support =
            history_.cool_without_support || original_.settings().get<Id::ChMode>() == "cool";
        const Deeds expected = original_.pass(now_ms_, live_, {&entry, 1});
        Deeds actual = fixed_.pass(now_ms_, live_, {&entry, 1});
        if (has(fixes_, Fix::F09)) {
            ot3::test::replace_all(actual.at(static_cast<std::size_t>(Kind::State)), ot3::test::kNoHold, "");
        }
        if (has(fixes_, Fix::D65)) {
            std::string& state = actual.at(static_cast<std::size_t>(Kind::State));
            state = ot3::test::without_curve_outside(state);
        }
        for (std::size_t i = 0; i < kKinds; ++i) {
            if (expected.at(i) != actual.at(i)) {
                INFO("kind ", i, " at ", now_ms_, "\noriginal: ", expected.at(i), "\nfixed: ", actual.at(i));
                check_explained(static_cast<Kind>(i));
                differed_.set(i);
            }
        }
    }
    void check_explained(Kind kind) const {
        if (has_explanation(kind)) {
            return;
        }
        CHECK(moves_messages(fixes_, kind));
        CHECK(ot3::test::unexplained_topic(fixes_, kind, original_, fixed_, history_) == "");
    }
    [[nodiscard]] bool has_explanation(Kind kind) const {
        for (std::size_t i = 0; i < kFixes; ++i) {
            if (fixes_.test(i) && explains(static_cast<Fix>(i), kind, history_)) {
                return true;
            }
        }
        return false;
    }

    Fixes fixes_;
    Version original_{Fixes()};
    Version fixed_;
    std::mt19937 random_;
    mqtt::LiveValues live_;
    History history_;
    std::uint32_t now_ms_ = 0xFFFF0000;  // the counter wraps after a minute
    bool connected_ = true;
    bool accepts_ = true;
    std::bitset<kKinds> differed_;
};

TEST_CASE("the same input gives the same messages while no fix is on") {
    for (std::uint32_t seed = 0; seed < 10; ++seed) {
        CHECK(Run(Fixes(), seed).pass_many(250).none());
    }
}

TEST_CASE("each fix alone makes a difference where it acts and nowhere else") {
    for (std::size_t fix = 0; fix < kFixes; ++fix) {
        INFO("fix ", fix);
        std::bitset<kKinds> differed;
        for (std::uint32_t seed = 0; seed < 10; ++seed) {
            differed |= Run(Fixes().set(fix), seed).pass_many(250);
        }
        CHECK(differed.any());
    }
}

TEST_CASE("every pair of fixes and all together explain every difference") {
    for (std::size_t first = 0; first < kFixes; ++first) {
        for (std::size_t second = first + 1; second < kFixes; ++second) {
            INFO("fixes ", first, " and ", second);
            (void)Run(Fixes().set(first).set(second), 100).pass_many(120);
        }
    }
    for (std::uint32_t seed = 0; seed < 10; ++seed) {
        CHECK(Run(Fixes().set(), seed).pass_many(250).any());
        // B183 explains everything once it has acted, so also without it.
        CHECK(Run(Fixes().set().reset(static_cast<std::size_t>(Fix::B183)), seed).pass_many(250).any());
    }
}

/// Sends the same to both versions and compares the settings afterwards.
TEST_CASE("after a refused or limited command the next good one makes both versions equal again") {
    struct Row {
        Fix fix;
        const char* name;
        const char* bad;
        const char* good;
    };
    for (const Row& row :
         {Row{Fix::B56, "max_modulation", "300", "60"}, Row{Fix::B60, "targetTemperature", "99", "19.5"},
          Row{Fix::B60, "targetTemperature_manual", "5", "50"}, Row{Fix::B60, "DHWSetpoint", "20", "48"}}) {
        INFO(row.name);
        Version original{Fixes()};
        Version fixed(Fixes().set(static_cast<std::size_t>(row.fix)));
        const mqtt::LiveValues live = ot3::test::live_after_start();
        const auto are_equal = [&] { return original.pass(0, live, {})[0] == fixed.pass(0, live, {})[0]; };
        CHECK(are_equal());
        original.command(row.name, row.bad, live.boiler);
        fixed.command(row.name, row.bad, live.boiler);
        CHECK_FALSE(are_equal());
        original.command(row.name, row.good, live.boiler);
        fixed.command(row.name, row.good, live.boiler);
        CHECK(are_equal());
    }
}

}  // namespace
