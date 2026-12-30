// Runs the device application on the PC and writes the trace of its hardware calls for tools/hw/compare_traces.py.
// Usage: device_trace SCENARIO MILLISECONDS FILE
#include <cstdlib>
#include <fstream>
#include <iostream>

#include "scenarios.h"

int main(int argc, char** argv) {
    using ot3::device_test::scenarios;
    const auto scenario = argc == 4 ? scenarios().find(argv[1]) : scenarios().end();
    if (scenario == scenarios().end()) {
        std::cerr << "usage: device_trace SCENARIO MILLISECONDS FILE\nscenarios:";
        for (const auto& [name, unused] : scenarios()) {
            std::cerr << ' ' << name;
        }
        std::cerr << '\n';
        return 2;
    }
    const auto end_ms = static_cast<std::uint32_t>(std::strtoul(argv[2], nullptr, 10));
    std::ofstream file(argv[3]);
    for (const std::string& line : ot3::device_test::run(scenario->second, end_ms)) {
        file << line << '\n';
    }
    return file.good() ? 0 : 2;
}
