// What moving_main.cpp notes: every call that writes or erases in the storage, seen at ESP-IDF's functions and not at
// ours. The linker leads the calls here first (--wrap, CMakeLists.txt). With real bytes (real_area.h) a write goes
// there too, and is refused where they refuse it.
#pragma once

#include <map>
#include <memory>
#include <ostream>
#include <string>
#include <vector>

#include "real_area.h"
#include "sim/board.h"

namespace ot3::test {

using Areas = std::map<std::string, std::unique_ptr<RealArea>>;

/// The areas with real bytes, if the test wants them: "nvs", "nvs1". Empty while only the settings are loaded.
Areas& real_areas();

/// "start", "flash" and "bytes" of each.
void print_areas(std::ostream& out);

/// Everything that writes or erases in the storage, for "watch".
class Watch {
public:
    static Watch& get();
    void now(const char* who) { who_ = who; }
    void print(std::ostream& out) const;
    void note(const std::string& name, const char* function, const std::string& key,
              const sim::Board::Namespace& before, const sim::Board::Namespace& after);

private:
    const char* who_ = "load";
    std::vector<std::string> lines_;
};

}  // namespace ot3::test
