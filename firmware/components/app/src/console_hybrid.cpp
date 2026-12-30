// The console command `algo` (specs/05a, section 10; specs/04b, 4.8).
#include <algorithm>
#include <array>
#include <cmath>
#include <span>

#include "console_answer.h"
#include "console_commands.h"
#include "ot3/network/hybrid_texts.h"
#include "ot3/number_text.h"

namespace ot3::app {
namespace {

void say_figure(std::string_view name, float value) {
    control::NumberBuffer number{};
    say(name, std::isfinite(value) ? control::write_number(static_cast<double>(value), control::Digits::Float, number)
                                   : "not known");
}

void say_figures(const network::HybridFigures& figures) {
    say("Since the start:");
    say_figure("burner starts: ", figures.starts);
    say_figure("minutes of burning: ", figures.burn_minutes);
    say_figure("mean burn, s: ", figures.mean_burn_s);
    say_figure("mean error of the room, K: ", figures.room_error_k);
    say_figure("return below 54 degrees, %: ", figures.cool_return_percent);
}

}  // namespace

/// Without a word: the present state.
bool ConsoleCommands::hybrid(Words arguments) {
    if (arguments.empty()) {
        show_hybrid(HybridView::State);
        return true;
    }
    const std::string_view word = arguments.front();
    if (arguments.size() == 1 && word == "cap") {
        show_hybrid(HybridView::Abilities);
        return true;
    }
    if (arguments.size() == 1 && word == "kpi") {
        show_hybrid(HybridView::Figures);
        return true;
    }
    return act_on_hybrid(arguments);
}

void ConsoleCommands::show_hybrid(HybridView view) {
    network::Readings readings;
    unit_.read(readings);
    std::array<char, network::kLongestHybridText> text{};
    switch (view) {
        case HybridView::State:
            say(network::hybrid_state_text(readings.hybrid.result, text));
            break;
        case HybridView::Abilities:
            say(network::capability_text(readings.hybrid.abilities, text));
            break;
        case HybridView::Figures:
            say_figures(readings.hybrid.figures);
            break;
    }
}

bool ConsoleCommands::act_on_hybrid(Words arguments) {
    struct Choice {
        std::string_view word;
        network::HybridAction action;
    };
    constexpr std::array kChoices = std::to_array<Choice>({
        {"calibrate", network::HybridAction::Calibrate},
        {"cancel", network::HybridAction::Cancel},
        {"reset", network::HybridAction::ForgetLearned},
        {"legionella", network::HybridAction::HeatWater},
    });
    if (arguments.size() != 1) {
        return false;
    }
    const auto* const choice = std::ranges::find(kChoices, arguments.front(), &Choice::word);
    if (choice == kChoices.end()) {
        return false;
    }
    say(unit_.act_on_hybrid(choice->action) ? "Done" : "Not possible now");
    return true;
}

}  // namespace ot3::app
