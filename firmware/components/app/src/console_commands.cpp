#include "console_commands.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <optional>
#include <utility>

#include "console_answer.h"
#include "ot3/board/console_port.h"
#include "ot3/number_text.h"
#include "ot3/settings_requests.h"
#include "typed_setting.h"

namespace ot3::app {
namespace {

using settings::Id;

constexpr std::uint32_t kRestartAfterMs = 500;  // so that the answer still gets out

/// Short forms of whole groups of commands: `4 reset` is `prefs reset`.
constexpr std::array<std::pair<std::string_view, std::string_view>, 2> kGroups{{{"4", "prefs"}, {"j", "wifi"}}};

/// A line is split at blanks; quotes have no meaning.
class SplitLine {
public:
    explicit SplitLine(std::string_view line) {
        while (count_ < kMostWords) {
            line.remove_prefix(std::min(line.find_first_not_of(' '), line.size()));
            if (line.empty()) {
                return;
            }
            const std::size_t length = std::min(line.find(' '), line.size());
            words_.at(count_) = line.substr(0, length);
            ++count_;
            line.remove_prefix(length);
        }
    }
    [[nodiscard]] std::span<const std::string_view> words() const { return std::span(words_).first(count_); }
    void replace_first(std::string_view word) { words_.front() = word; }

private:
    static constexpr std::size_t kMostWords = 10;

    std::array<std::string_view, kMostWords> words_{};
    std::size_t count_ = 0;
};

}  // namespace

std::span<const ConsoleCommands::Command> ConsoleCommands::commands() {
    using Self = ConsoleCommands;
    static constexpr std::array kCommands = std::to_array<Command>({
        {"help", "", "", nullptr, &Self::help},
        {"reboot", "3", "", &Self::reboot},
        {"mac", "l", "", nullptr, &Self::show_unit},
        {"ip", "", "", &Self::show_address},
        {"wifi scan", "", "", &Self::scan_wifi},
        {"wifi reset", "2", "", &Self::reset_wifi},
        {"wifi set", "", "<ssid> <password>", &Self::set_wifi},
        {"wifi", "j", "scan | reset | [set] <ssid> <password>", &Self::set_wifi},
        {"prefs show", "", "", &Self::show_settings},
        {"prefs reset", "8", "", &Self::reset_settings},
        {"prefs set", "", "<key> <value>", &Self::set_setting},
        {"prefs", "4", "show | reset | set <key> <value>", nullptr},
        {"mqtt", "", "<ip> <user> <password>", &Self::mqtt},
        {"7", "", "<mqtt ip>", &Self::mqtt_address},
        {"5", "", "<mqtt user>", &Self::mqtt_user},
        {"6", "", "<mqtt password>", &Self::mqtt_password},
        {"ble scan", "1", "", &Self::scan_bluetooth},
        {"ble debug", "k", "", &Self::show_bluetooth},
        {"otgw", "d", "enable | disable", &Self::log_opentherm},
        {"ch mode", "9", "off | heat | manual | cool", &Self::heating_mode},
        {"ch setpoint", "b", "<temperature>, in the mode manual", &Self::manual_setpoint},
        {"ch limit", "e", "<temperature>", &Self::highest_setpoint},
        {"ch min", "h", "<temperature>", &Self::lowest_setpoint},
        {"roomtemp filter", "i", "<above 0, up to 1>", &Self::room_filter},
        {"interror", "c", "<0 to 80>", &Self::integral},
        {"sleep", "", "on | off", &Self::sleep},
        {"algo", "", "[cap | kpi | calibrate | cancel | reset | legionella]", &Self::hybrid},
    });
    return kCommands;
}

bool ConsoleCommands::matches(const Command& command, Words words, Words& arguments) {
    if (!command.short_form.empty() && words.front() == command.short_form) {
        arguments = words.subspan(1);
        return true;
    }
    const SplitLine split(command.name);
    const Words name = split.words();
    if (words.size() < name.size() || !std::ranges::equal(name, words.first(name.size()))) {
        return false;
    }
    arguments = words.subspan(name.size());
    return true;
}

void ConsoleCommands::run(std::string_view line) {
    SplitLine split(line);
    if (split.words().empty()) {
        return;
    }
    for (const auto& [short_form, name] : kGroups) {
        if (split.words().front() == short_form) {
            split.replace_first(name);
        }
    }
    for (const Command& command : commands()) {
        Words arguments;
        if (!matches(command, split.words(), arguments)) {
            continue;
        }
        if (!carry_out(command, arguments)) {
            board::ConsolePort::write("Usage: ");
            board::ConsolePort::write(command.name);
            say(" ", command.usage);
        }
        return;
    }
    say("Unknown command. Type: help");
}

bool ConsoleCommands::carry_out(const Command& command, Words arguments) {
    if (command.answer != nullptr) {
        return command.answer(arguments);
    }
    return command.action != nullptr && (this->*command.action)(arguments);
}

bool ConsoleCommands::help(Words /*arguments*/) {
    for (const Command& command : commands()) {
        if (!command.short_form.empty()) {
            board::ConsolePort::write(command.short_form);
            board::ConsolePort::write(", ");
        }
        board::ConsolePort::write(command.name);
        say(" ", command.usage);
    }
    return true;
}

bool ConsoleCommands::reboot(Words arguments) {
    if (!arguments.empty()) {
        return false;
    }
    unit_.restart(kRestartAfterMs);
    say("Restarting");
    return true;
}

bool ConsoleCommands::show_address(Words arguments) {
    const network::Status& status = network_.status();
    if (!status.setup_address.empty()) {
        say("Set-up network: ", status.setup_address);
    }
    say("Address: ", status.station_address.empty() ? "not connected" : status.station_address);
    return arguments.empty();
}

/// `wifi set` and `wifi`. A forgotten password does not make "set" the name of the network, because `wifi set` is
/// looked for first (B143).
bool ConsoleCommands::set_wifi(Words arguments) {
    if (arguments.size() != 2) {
        return false;
    }
    network_.set_wifi(arguments.front(), arguments.back());
    waits_for_storing_ = true;
    return true;
}

/// The unit restarts only when the network is really stored, which takes up to 1.5 s.
void ConsoleCommands::report_storing() {
    using Keeping = network::Status::Keeping;
    const Keeping keeping = network_.status().keeping;
    if (!waits_for_storing_ || keeping == Keeping::Storing) {
        return;
    }
    waits_for_storing_ = false;
    if (keeping == Keeping::Failed) {
        say("Not saved, please try again");
        return;
    }
    unit_.restart(kRestartAfterMs);
    say("Stored. Restarting");
}

bool ConsoleCommands::scan_wifi(Words arguments) {
    if (!arguments.empty()) {
        return false;
    }
    network_.start_scan();
    waits_for_scan_ = network_.status().scan == network::Status::Scan::Running;
    say(waits_for_scan_ ? "Searching" : "The search cannot start now");
    return true;
}

void ConsoleCommands::pass() {
    report_storing();
    report_scan();
}

void ConsoleCommands::report_scan() {
    const network::Status& status = network_.status();
    if (!waits_for_scan_ || status.scan == network::Status::Scan::Running) {
        return;
    }
    waits_for_scan_ = false;
    if (status.scan == network::Status::Scan::None) {
        say("The search has failed");
        return;
    }
    for (const std::string_view name : status.found) {
        say(name);
    }
    say("End of the search");
}

bool ConsoleCommands::reset_wifi(Words arguments) {
    if (!arguments.empty()) {
        return false;
    }
    unit_.reset(network::Reset::Wifi);
    say("The Wi-Fi network is forgotten. Restarting");
    return true;
}

bool ConsoleCommands::show_settings(Words arguments) {
    if (!arguments.empty()) {
        return false;
    }
    for (const settings::Row& row : settings::kTable) {
        control::NumberBuffer number{};
        board::ConsolePort::write(row.key);
        say(" = ", shown_setting(row.id, settings_.values().value(row.id), number));
    }
    return true;
}

bool ConsoleCommands::reset_settings(Words arguments) {
    if (!arguments.empty()) {
        return false;
    }
    unit_.reset(network::Reset::Settings);
    say("All settings have their defaults. Restarting");
    return true;
}

bool ConsoleCommands::set_setting(Words arguments) {
    if (arguments.size() != 2) {
        return false;
    }
    if (const std::optional<Id> id = settings::find_key(arguments.front())) {
        store(*id, arguments.back());
    } else {
        say("There is no setting ", arguments.front());
    }
    return true;
}

void ConsoleCommands::store(Id id, std::string_view word) {
    say(store_typed(settings_.values(), id, word) ? "Stored: " : "Not taken: ", settings::row_of(id).key);
}

bool ConsoleCommands::store_only(Id id, Words arguments) {
    if (arguments.size() != 1) {
        return false;
    }
    store(id, arguments.front());
    return true;
}

bool ConsoleCommands::mqtt(Words arguments) {
    constexpr std::array kSettings{Id::MqttIp, Id::MqttUser, Id::MqttPass};
    if (arguments.size() != kSettings.size()) {
        return false;
    }
    auto word = arguments.begin();
    for (const Id id : kSettings) {
        store(id, *word);
        ++word;
    }
    return true;
}

bool ConsoleCommands::mqtt_address(Words arguments) {
    return store_only(Id::MqttIp, arguments);
}

bool ConsoleCommands::mqtt_user(Words arguments) {
    return store_only(Id::MqttUser, arguments);
}

bool ConsoleCommands::mqtt_password(Words arguments) {
    return store_only(Id::MqttPass, arguments);
}

bool ConsoleCommands::scan_bluetooth(Words arguments) {
    if (!arguments.empty()) {
        return false;
    }
    say(unit_.start_bluetooth_scan() ? "Searching. The web page shows the result" : "The search cannot start now");
    return true;
}

bool ConsoleCommands::log_opentherm(Words arguments) {
    return arguments.size() == 1 && switch_position(arguments.front()).has_value() &&
           store_only(Id::OtPrint, arguments);
}

bool ConsoleCommands::heating_mode(Words arguments) {
    return arguments.size() == 1 && settings::is_heating_mode(arguments.front()) && store_only(Id::ChMode, arguments);
}

bool ConsoleCommands::manual_setpoint(Words arguments) {
    return settings_.values().get<Id::ChMode>() == "manual" && store_only(Id::ManualSetpoint, arguments);
}

bool ConsoleCommands::highest_setpoint(Words arguments) {
    return store_only(Id::ChLimit, arguments);
}

bool ConsoleCommands::lowest_setpoint(Words arguments) {
    return store_only(Id::ChMin, arguments);
}

bool ConsoleCommands::room_filter(Words arguments) {
    return store_only(Id::RoomTempFilter, arguments);
}

bool ConsoleCommands::integral(Words arguments) {
    constexpr float kHighest = 80.0F;
    const auto value = arguments.size() == 1 ? control::parse_number(arguments.front()) : std::nullopt;
    if (!value || *value < 0.0F || *value > kHighest) {
        return false;
    }
    say(unit_.set_integral(*value) ? "Taken" : "Not taken: the control cannot use this value now");
    return true;
}

/// Acts at once. All changed settings are saved at once too, as in the original.
bool ConsoleCommands::sleep(Words arguments) {
    const auto allowed = arguments.size() == 1 ? switch_position(arguments.front()) : std::nullopt;
    if (!allowed) {
        return false;
    }
    settings_.values().set<Id::SleepDisable>(!*allowed);
    settings_.save_now();
    say(*allowed ? "Light sleep is allowed" : "No light sleep");
    return true;
}

}  // namespace ot3::app
