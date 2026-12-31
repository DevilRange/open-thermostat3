// Weeks with lost sensors (lost_values.h), before and after, in several houses. Started by hand:
// system_lost_values [DAYS [HOUSES [THREADS]]]
#include "../lost_values.h"

#include <array>
#include <iostream>
#include <span>
#include <string>
#include <vector>

#include "../campaign.h"

namespace {

struct Variant {
    bool loses;
    bool fallback;
    bool bridge;
};
constexpr std::array<Variant, 5> kVariants{
    {{false, true, true}, {true, false, false}, {true, true, false}, {true, false, true}, {true, true, true}}};

}  // namespace

int main(int count, char** arguments) {
    using namespace ot3::sim;
    const std::span<char*> given(arguments, static_cast<std::size_t>(count));
    const auto number = [&given](std::size_t place, int standard) {
        return given.size() > place ? std::stoi(given[place]) : standard;
    };
    const int days = number(1, 28);
    const int houses = number(2, 2);
    std::vector<LostValues> runs;
    for (const Algorithm algorithm : {Algorithm::Pid, Algorithm::Curve, Algorithm::Hybrid}) {
        for (const std::uint8_t protection : {std::uint8_t{0}, std::uint8_t{2}}) {
            for (const double tap_minutes : {0.0, 30.0}) {
                for (int house = 0; house < houses; ++house) {
                    for (const Variant& variant : kVariants) {
                        runs.push_back({.algorithm = algorithm,
                                        .days = days,
                                        .house = house,
                                        .outside_c = house % 2 == 0 ? 0.0 : 8.0,
                                        .tap_minutes = tap_minutes,
                                        .burner_protection = protection,
                                        .fallback = variant.fallback,
                                        .bridge = variant.bridge,
                                        .loses = variant.loses});
                    }
                }
            }
        }
    }
    std::vector<std::string> lines(runs.size());
    in_parallel(static_cast<int>(runs.size()), number(3, 4), [&runs, &lines](int i) {
        const auto place = static_cast<std::size_t>(i);
        lines[place] = line_of(runs[place], run(runs[place]));
    });
    std::cout << heading_of_lost_values();
    for (const std::string& line : lines) {
        std::cout << line;
    }
    return 0;
}
