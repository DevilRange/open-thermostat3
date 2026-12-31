// Starts the device application on the settings of the original, for tools/hw/moving.py (F11).
//
//     device_moving STORAGE RESULT SECONDS ROOM_TEMPERATURE [CHANGES]
//     device_moving --commit
//
// STORAGE has one entry per line, separated by tabs: namespace, key, type (b i u l s x, as sim::FlashEntry), content
// in hex. The namespaces in our own partition are called "nvs1/NAME". A line "!" means that nothing works in it,
// a line "clock" with a Unix time that the clock is right from the start. Without it the clock is not set.
// A line "boiler", data ID, value: what the simulated boiler answers to this message. A line "installed": this version
// was just installed by another one, for example by the original, so the bootloader does not call it confirmed.
//
// A line "area", `nvs` or `nvs1`, FILE: the real bytes of this area instead of single entries (real_area.h). The
// entries are read from it, every write goes into it and is refused where the storage library refuses it.
//
// RESULT has "use" for each setting right after loading, "bad" for each stored value that cannot be used, "call" for
// each write to the storage, each message to the STM32 and each restart, "entry" for each entry at the end.
// "watch" has every call that writes or erases in the storage, seen at ESP-IDF's functions and not at ours: time in ms,
// "load" (only the settings are loaded), "run" or "person" (CHANGES), namespace, function, key, old and new content as
// type and hex, "-" for none. A write that was refused has the same content twice.
// With an "area": "start", area, error of its start; "flash", number in the order of time, area, place, bytes
// written in hex, or "erase" and the size, for each change of the flash; "bytes", area, content at the end; "refused"
// for each setting that was changed at the end and could not be saved.
//
// With 0 SECONDS only the settings are loaded and changed, the application does not run.
//
// CHANGES has lines "key, content in hex": settings that are changed and saved after the run. The key "*" is a reset
// of all settings.
#include <algorithm>
#include <array>
#include <bitset>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "commit.h"
#include "moving_watch.h"
#include "nvs_storage.h"
#include "ot3/our_entries.h"
#include "ot3/settings.h"
#include "ot3/settings_storage.h"
#include "own_area.h"
#include "real_area.h"
#include "sim/board.h"
#include "sim/kernel.h"
#include "sim/trace.h"

extern "C" void app_main();

namespace {

using ot3::settings::Settings;
using ot3::settings::Value;
using ot3::sim::Board;
using ot3::sim::Bytes;
using ot3::test::Areas;
using ot3::test::real_areas;
using ot3::test::Watch;
using Fields = std::vector<std::string>;

constexpr const char* kSettings = "ot-thermostat";
constexpr const char* kOurs = "ot3";
constexpr const char* kReset = "*";
constexpr const char* kOwnAreaFails = "!";
constexpr const char* kClock = "clock";
constexpr const char* kBoiler = "boiler";
constexpr const char* kInstalled = "installed";
constexpr const char* kArea = "area";
constexpr const char* kNvs1 = "nvs1";
constexpr std::uint8_t kTouchAddress = 0x5D;

using BoilerValues = std::map<std::uint8_t, std::uint16_t>;

/// More answers of the boiler, or others than usual.
BoilerValues& boiler_values() {
    static BoilerValues values;
    return values;
}

/// Unix time at the start. The clock of the chip starts in 1970.
std::time_t& start_time() {
    static std::time_t seconds = 0;
    return seconds;
}

bool& just_installed() {
    static bool installed = false;
    return installed;
}

Bytes read_bytes(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    Bytes bytes(std::istreambuf_iterator<char>(file), {});
    if (bytes.empty()) {
        throw std::runtime_error("cannot be read: " + path);
    }
    return bytes;
}

std::vector<Fields> read_file(const char* path) {
    std::vector<Fields> lines;
    std::ifstream file(path);
    for (std::string line; std::getline(file, line);) {
        Fields fields;
        std::istringstream text(line);
        for (std::string field; std::getline(text, field, '\t');) {
            fields.push_back(field);
        }
        lines.push_back(fields);
    }
    return lines;
}

Bytes from_hex(const std::string& text) {
    constexpr int kHex = 16;
    Bytes bytes;
    for (std::size_t at = 0; at + 1 < text.size(); at += 2) {
        bytes.push_back(static_cast<std::uint8_t>(std::stoul(text.substr(at, 2), nullptr, kHex)));
    }
    return bytes;
}

Bytes content_of(const Value& value) {
    return std::visit(
        [](const auto& content) -> Bytes {
            using Content = std::decay_t<decltype(content)>;
            if constexpr (std::is_same_v<Content, std::string_view>) {
                return {content.begin(), content.end()};
            } else {
                Bytes bytes(sizeof(content));
                std::memcpy(bytes.data(), &content, sizeof(content));
                return bytes;
            }
        },
        value);
}

/// The value with this content, of the same type as `like`. A text is a view of `content`.
Value value_with(const Bytes& content, const std::string& text, const Value& like) {
    Value value = like;
    std::visit(
        [&](auto& target) {
            using Content = std::decay_t<decltype(target)>;
            if constexpr (std::is_same_v<Content, std::string_view>) {
                target = text;
            } else {
                std::memcpy(&target, content.data(), std::min(content.size(), sizeof(target)));
            }
        },
        value);
    return value;
}

/// Our settings on the storage of the present board, loaded and saved by our own code.
class SettingsOnFlash {
public:
    SettingsOnFlash() {
        if (!storage_.open(kSettings)) {
            throw std::runtime_error("the storage does not open");
        }
        // Without it our own settings have their defaults.
        static_cast<void>(ours_.open(kOurs, ot3::app::own_area::kPartition));
        bad_ = ot3::settings::load_settings(settings_, pair_, kFixes);
        if (ot3::settings::has_never_heated(pair_)) {  // as SettingsPart::load()
            ot3::settings::set_start_values(settings_);
        }
    }
    void print(std::ostream& out) const {
        for (const auto& row : ot3::settings::kTable) {
            out << "use\t" << row.key << '\t' << ot3::sim::hex(content_of(settings_.value(row.id))) << '\n';
            if (bad_[ot3::settings::index_of(row.id)]) {
                out << "bad\t" << row.key << '\n';
            }
        }
    }
    void change(const std::string& key, const Bytes& content) {
        if (key == kReset) {
            ot3::settings::reset_as_new(settings_, true);
            was_reset_ = true;
            return;
        }
        const auto row = std::ranges::find(ot3::settings::kTable, key, &ot3::settings::Row::key);
        const std::string text(content.begin(), content.end());
        if (row == ot3::settings::kTable.end() || !settings_.set(row->id, value_with(content, text, row->standard))) {
            throw std::runtime_error("cannot be set: " + key);
        }
    }
    void save(std::ostream& out) {
        const std::bitset<ot3::settings::kCount> refused = saver_.before_restart(settings_, pair_, kFixes);
        if (refused.any() && real_areas().empty()) {
            throw std::runtime_error("a setting could not be saved");
        }
        for (const auto& row : ot3::settings::kTable) {
            if (refused[ot3::settings::index_of(row.id)]) {
                out << "refused\t" << row.key << '\n';
            }
        }
        if (was_reset_) {
            ot3::erase_our_other_entries(ours_);
        }
    }

private:
    static constexpr ot3::settings::SettingsDeviations kFixes{};
    std::array<char, ot3::app::NvsStorage::kTextBufferBytes> text_{};
    ot3::app::NvsStorage storage_{text_};
    ot3::app::NvsStorage ours_{text_};
    ot3::StoragePair pair_{storage_, ours_};
    std::bitset<ot3::settings::kCount> bad_;
    bool was_reset_ = false;
    Settings settings_;
    ot3::settings::Saver saver_;
};

constexpr std::array<const char*, 5> kNamespaces{kSettings, "ot-hold", "wifi-recover", "nvs1/ot3", "nvs1/ot3-update"};

using Stored = std::map<std::string, Board::Namespace>;

/// The areas are started once, and their entries are what the simulated board begins with.
void read_area(const std::string& name, const std::string& path, Stored& stored, Areas& areas) {
    auto area = std::make_unique<ot3::test::RealArea>(read_bytes(path));
    for (const ot3::test::AreaEntry& entry : area->entries()) {
        stored[name == kNvs1 ? name + "/" + entry.space : entry.space][entry.key] = {.type = entry.type,
                                                                                     .content = entry.content};
    }
    areas[name] = std::move(area);
}

Stored read_storage(const char* path, Areas& areas) {
    Stored stored;
    for (const Fields& line : read_file(path)) {
        if (line.at(0) == kOwnAreaFails) {
            stored[kOwnAreaFails];
            continue;
        }
        if (line.at(0) == kArea) {
            read_area(line.at(1), line.at(2), stored, areas);
            continue;
        }
        if (line.at(0) == kClock) {
            start_time() = static_cast<std::time_t>(std::stoll(line.at(1)));
            continue;
        }
        if (line.at(0) == kInstalled) {
            just_installed() = true;
            continue;
        }
        if (line.at(0) == kBoiler) {
            boiler_values()[static_cast<std::uint8_t>(std::stoul(line.at(1)))] =
                static_cast<std::uint16_t>(std::stoul(line.at(2)));
            continue;
        }
        stored[line.at(0)][line.at(1)] = {.type = line.at(2).at(0),
                                          .content = from_hex(line.size() > 3 ? line[3] : "")};
    }
    return stored;
}

void fill(Board& board, const Stored& stored) {
    for (const auto& [name, entries] : stored) {
        if (name == kOwnAreaFails) {
            board.break_flash(ot3::sim::FlashFault::OwnArea);
        } else {
            board.flash_namespace(name) = entries;
        }
    }
}

void print_settings_in_use(const Stored& stored, std::ostream& out) {
    ot3::sim::Trace trace;
    ot3::sim::Kernel kernel(trace);
    Board board(kernel);
    board.set_clock(start_time());  // never the clock of this computer: no result may depend on the time of day
    fill(board, stored);
    std::make_unique<SettingsOnFlash>()->print(out);
}

void run_application(const Stored& stored, const Fields& arguments, std::ostream& out) {
    constexpr std::uint8_t kHighestHotWater = 56;
    constexpr std::uint16_t kFiftyDegrees = 0x3200;
    ot3::sim::Trace trace;
    ot3::sim::Kernel kernel(trace);
    Board board(kernel);
    board.set_clock(start_time());  // never the clock of this computer: no result may depend on the time of day
    fill(board, stored);
    board.connect_aht20(std::stof(arguments.at(3)));
    board.connect_gt911(kTouchAddress);
    board.set_boiler_value(kHighestHotWater, kFiftyDegrees);  // as the simulated boiler of the original
    for (const auto& [id, value] : boiler_values()) {
        board.set_boiler_value(id, value);
    }
    if (just_installed()) {
        board.set_new_version();
    }
    if (const auto seconds = static_cast<std::uint32_t>(std::stoul(arguments.at(2))); seconds > 0) {
        Watch::get().now("run");
        kernel.start_main(app_main);
        kernel.run_until(seconds * 1000);
    }
    if (arguments.size() > 4) {
        Watch::get().now("person");
        const auto settings = std::make_unique<SettingsOnFlash>();
        for (const Fields& line : read_file(arguments[4].c_str())) {
            settings->change(line.at(0), from_hex(line.size() > 1 ? line[1] : ""));
        }
        settings->save(out);
    }
    for (const std::string& line : trace.lines()) {
        if (line.find("\"nvs_") != std::string::npos || line.find("uart_write_bytes") != std::string::npos ||
            line.find("esp_restart") != std::string::npos) {
            out << "call\t" << line << '\n';
        }
    }
    Watch::get().print(out);
    ot3::test::print_areas(out);
    for (const char* name : kNamespaces) {
        for (const auto& [key, entry] : board.flash_namespace(std::string(name))) {
            out << "entry\t" << name << '\t' << key << '\t' << entry.type << '\t' << ot3::sim::hex(entry.content)
                << '\n';
        }
    }
    out.flush();
    std::_Exit(out.good() ? 0 : 1);  // the application lives for ever
}

}  // namespace

int main(int argc, char** argv) {
    const Fields arguments(argv + 1, argv + argc);
    if (arguments == Fields{"--commit"}) {
        std::cout << ot3::test::commit_of_program() << '\n';
        return 0;
    }
    if (arguments.size() != 4 && arguments.size() != 5) {
        std::cerr << "usage: device_moving STORAGE RESULT SECONDS ROOM_TEMPERATURE [CHANGES]\n";
        return 2;
    }
    try {
        Areas areas;
        const Stored stored = read_storage(argv[1], areas);
        std::ofstream result(argv[2]);
        print_settings_in_use(stored, result);
        real_areas() = std::move(areas);
        run_application(stored, arguments, result);
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
    }
    return 1;
}
