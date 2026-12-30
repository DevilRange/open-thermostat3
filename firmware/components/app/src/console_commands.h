#pragma once

#include <cstdint>
#include <span>
#include <string_view>

#include "ot3/board/pinned.h"
#include "ot3/network/network.h"
#include "ot3/network/unit.h"
#include "settings_part.h"

namespace ot3::app {

/// The commands of the serial console (specs/05a, section 10), carried out by the main loop. The specs do not say how
/// the original words its answers, so these are our own. Passwords are never shown.
class ConsoleCommands : private board::Pinned {
public:
    ConsoleCommands(network::MainLoop& unit, network::Network& network, SettingsPart& settings)
        : unit_(unit), network_(network), settings_(settings) {}

    /// Carries out one line. The answer goes to the port.
    void run(std::string_view line);
    /// In every pass: what has come of a search for networks, or of storing one.
    void pass();

private:
    using Words = std::span<const std::string_view>;
    /// False if the words are not right for the command: then its usage is shown.
    using Action = bool (ConsoleCommands::*)(Words arguments);
    /// The same for a command that needs none of the parts.
    using Answer = bool (*)(Words arguments);
    struct Command {
        std::string_view name;  ///< one or two words
        std::string_view short_form;
        std::string_view usage;  ///< the arguments
        Action action;           ///< without this and the next one only the usage is shown
        Answer answer = nullptr;
    };
    static std::span<const Command> commands();
    /// The words behind the name, if the line begins with it.
    [[nodiscard]] static bool matches(const Command& command, Words words, Words& arguments);

    [[nodiscard]] bool carry_out(const Command& command, Words arguments);

    static bool help(Words arguments);
    bool reboot(Words arguments);
    static bool show_unit(Words arguments);
    bool show_address(Words arguments);
    bool scan_wifi(Words arguments);
    bool reset_wifi(Words arguments);
    bool set_wifi(Words arguments);
    bool show_settings(Words arguments);
    bool reset_settings(Words arguments);
    bool set_setting(Words arguments);
    bool mqtt(Words arguments);
    bool mqtt_address(Words arguments);
    bool mqtt_user(Words arguments);
    bool mqtt_password(Words arguments);
    bool scan_bluetooth(Words arguments);
    bool show_bluetooth(Words arguments);
    bool log_opentherm(Words arguments);
    bool heating_mode(Words arguments);
    bool manual_setpoint(Words arguments);
    bool highest_setpoint(Words arguments);
    bool lowest_setpoint(Words arguments);
    bool room_filter(Words arguments);
    bool integral(Words arguments);
    bool sleep(Words arguments);
    bool hybrid(Words arguments);
    enum class HybridView : std::uint8_t { State, Abilities, Figures };
    void show_hybrid(HybridView view);
    bool act_on_hybrid(Words arguments);

    void report_storing();
    void report_scan();
    /// Says whether the value was taken.
    void store(settings::Id id, std::string_view word);
    [[nodiscard]] bool store_only(settings::Id id, Words arguments);

    network::MainLoop& unit_;
    network::Network& network_;
    SettingsPart& settings_;
    bool waits_for_scan_ = false;
    bool waits_for_storing_ = false;
};

}  // namespace ot3::app
