// What is accepted as a firmware file (F08, sections 2.3 and 3).
#include <doctest/doctest.h>

#include <array>
#include <map>
#include <random>
#include <string>

#include "firmware_image.h"
#include "ot3/update/firmware_file.h"

namespace ot3::update {
namespace {

using test::check_file;
using test::check_head;
using test::File;
using test::ImageRecipe;
using test::make_image;

constexpr Thermostat kUnit = {
    .slot_bytes = 3997696, .chip = {.value = 2}, .efuse_block = {.value = 103}, .number = {2, 0, 0, 0, 0, 1}};

FileFault fault_of(const File& file) {
    return check_file(file, kUnit).fault;
}

std::span<const std::uint8_t> head_of(const File& file) {
    return std::span(file).first(std::min(file.size(), kHeadBytes));
}

File made(auto&& change) {
    ImageRecipe recipe;
    change(recipe);
    return make_image(recipe);
}

/// One file for each check.
std::map<FileFault, File> refused_files() {
    File damaged = make_image();
    damaged[20000] ^= 1;
    File cut = make_image();
    cut.resize(cut.size() - 1000);
    File too_large = make_image();
    too_large.resize(kUnit.slot_bytes + 1);
    return {
        {FileFault::Size, too_large},
        {FileFault::Stm32, test::make_stm32_file()},
        {FileFault::Packed, File{0x1F, 0x8B, 8, 0}},
        {FileFault::Full, test::make_full_image()},
        {FileFault::NotFirmware, File(500, '<')},
        {FileFault::Chip, made([](ImageRecipe& recipe) { recipe.chip = 0; })},
        {FileFault::Project, made([](ImageRecipe& recipe) { recipe.project = "smart-lamp"; })},
        {FileFault::NoSum, made([](ImageRecipe& recipe) { recipe.has_digest = 0; })},
        {FileFault::Cut, cut},
        {FileFault::Damaged, damaged},
        {FileFault::Unit, made([](ImageRecipe& recipe) { recipe.project = test::kVendorsProject; })},
    };
}

TEST_CASE("update file: a good one, and what it says about itself") {
    const File file = make_image();
    const FileReport report = check_file(file, kUnit);
    Digest build{};
    build.fill(0x11);
    CHECK(report.fault == FileFault::None);
    CHECK(report.facts.version.view() == "1.3.0");
    CHECK(report.facts.project.view() == "open_thermostat3");
    CHECK(report.facts.built.view() == "2026-12-29 18:20");
    CHECK(report.facts.build == build);
    CHECK(report.facts.size == file.size());
    CHECK_FALSE(report.facts.is_vendors);
}

TEST_CASE("update file: what the beginning of a slot says") {
    const File file = make_image();
    FileFacts facts;
    REQUIRE(read_facts(head_of(file), facts));
    const FileFacts expected = check_file(file, kUnit).facts;
    CHECK(facts.version.view() == expected.version.view());
    CHECK(facts.project.view() == expected.project.view());
    CHECK(facts.build == expected.build);

    CHECK_FALSE(read_facts(File(kHeadBytes, 0xFF), facts));  // erased
    CHECK(facts.version.view().empty());                     // nothing is left of the program before
    CHECK_FALSE(read_facts(std::span(file).first(100), facts));
    CHECK_FALSE(read_facts({}, facts));
}

TEST_CASE("update file: longer than its header says, as a slot read out by USB") {
    File file = make_image();
    const std::size_t size = file.size();
    file.resize(kUnit.slot_bytes, 0xFF);
    const FileReport report = check_file(file, kUnit);
    CHECK(report.fault == FileFault::None);
    CHECK(report.facts.size == size);
}

/// Where the vendor's program names its unit: three bytes, the number, three bytes.
File place_of(const UnitNumber& number) {
    File place = {0x23, 0x40, 0x29};
    place.insert(place.end(), number.begin(), number.end());
    for (const std::uint8_t byte : std::to_array<std::uint8_t>({0x67, 0x3F, 0x24})) {
        place.push_back(byte);
    }
    return place;
}

/// A program of the vendor with `places` in its second segment, at an odd offset.
File vendors_file(const std::vector<File>& places) {
    return made([&](ImageRecipe& recipe) {
        recipe.project = test::kVendorsProject;
        recipe.internal = File(401, 0x36);
        for (const File& place : places) {
            recipe.internal.insert(recipe.internal.end(), place.begin(), place.end());
            recipe.internal.push_back(0x36);
        }
        recipe.internal.resize((recipe.internal.size() + 3) / 4 * 4, 0x36);
    });
}

TEST_CASE("update file: the vendor's program that was made for this unit") {
    const File file = vendors_file({place_of(kUnit.number)});
    const FileReport report = check_file(file, kUnit);
    CHECK(report.fault == FileFault::None);
    CHECK(report.facts.is_vendors);

    // Cut out of a backup of the whole flash (F11, B2): the rest of the slot comes with it. It may be erased or hold
    // what is left of a longer program, also the number once more.
    File slot = file;
    slot.resize(kUnit.slot_bytes, 0xFF);
    CHECK(fault_of(slot) == FileFault::None);
    CHECK(check_file(slot, kUnit).facts.size == file.size());
    const File other = vendors_file({place_of({2, 0, 0, 0, 0, 9})});
    std::ranges::copy(other, slot.begin() + static_cast<std::ptrdiff_t>(file.size()));
    CHECK(fault_of(slot) == FileFault::None);
}

TEST_CASE("update file: the vendor's program with any other number would not heat, so it is refused") {
    const UnitNumber own = kUnit.number;
    File no_end = place_of(own);
    no_end.back() ^= 1;
    for (const std::vector<File>& places : std::vector<std::vector<File>>{
             {},                              // nowhere
             {place_of({})},                  // as published: empty
             {place_of({2, 0, 0, 0, 0, 0})},  // one bit
             {place_of({1, 0, 0, 0, 0, 2})},  // backwards
             {place_of(UnitNumber{0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF})},
             {place_of(own), place_of(own)},  // twice
             {place_of({}), place_of(own)},
             {no_end},
         }) {
        CHECK(fault_of(vendors_file(places)) == FileFault::Unit);
    }
    Thermostat unknown = kUnit;  // its own number could not be read: an empty place is not the same number
    unknown.number = {};
    CHECK(check_file(vendors_file({place_of({})}), unknown).fault == FileFault::Unit);

    File damaged = vendors_file({place_of(own)});
    damaged[damaged.size() - 1] ^= 1;
    CHECK(fault_of(damaged) == FileFault::Damaged);
}

TEST_CASE("update file: the number is found wherever a step of the check ends") {
    const File file = vendors_file({place_of(kUnit.number)});
    for (std::size_t step = 1; step <= 40; ++step) {
        CAPTURE(step);
        FileCheck check(file, kUnit);
        while (!check.advance(step)) {
        }
        CHECK(check.report().fault == FileFault::None);
    }
}

TEST_CASE("update file: each check has its own answer") {
    for (const auto& [fault, file] : refused_files()) {
        CAPTURE(static_cast<int>(fault));
        CHECK(fault_of(file) == fault);
        CHECK(check_file(file, kUnit).facts.size == 0);
    }
    CHECK(check_file(refused_files().at(FileFault::Project), kUnit).facts.project.view() == "smart-lamp");
    CHECK(check_file(refused_files().at(FileFault::Unit), kUnit).facts.is_vendors);
    CHECK(fault_of(File{'P', 'K', 3, 4}) == FileFault::Packed);
}

TEST_CASE("update file: a build for the emulator is not taken by a thermostat, but by another one like it") {
    constexpr std::string_view kEmulated = "open_thermostat3_emulator";
    const File file = made([kEmulated](ImageRecipe& recipe) { recipe.project = kEmulated; });
    CHECK(fault_of(file) == FileFault::Project);
    Thermostat emulated = kUnit;
    emulated.project = kEmulated;
    CHECK(check_file(file, emulated).fault == FileFault::None);
    CHECK(check_file(make_image({}), emulated).fault == FileFault::Project);
}

TEST_CASE("update file: the first 33 KB decide everything up to the missing checksum") {
    for (const auto& [fault, file] : refused_files()) {
        CAPTURE(static_cast<int>(fault));
        const bool is_seen_early = fault <= FileFault::NoSum;
        CHECK(check_head(head_of(file), file.size(), kUnit).fault == (is_seen_early ? fault : FileFault::None));
    }
    const File good = make_image();
    CHECK(check_head(head_of(good), good.size(), kUnit).fault == FileFault::None);
    CHECK(check_head(head_of(good), good.size(), kUnit).facts.version.view() == "1.3.0");
}

TEST_CASE("update file: the same answer in steps of any size") {
    std::map<FileFault, File> files = refused_files();
    files[FileFault::None] = make_image();
    for (const std::size_t step : {1000U, 4096U, 65536U}) {
        for (const auto& [fault, file] : files) {
            FileCheck check(file, kUnit);
            std::size_t steps = 1;
            while (!check.advance(step)) {
                ++steps;
            }
            CHECK(check.report().fault == fault);
            CHECK(steps <= file.size() / step + 1);
            CHECK(check.advance(step));  // asking again changes nothing
            CHECK(check.report().fault == fault);
        }
    }
}

TEST_CASE("update file: every length from 0 to 400 bytes") {
    constexpr std::size_t kDescribed = 32 + 256;
    const File good = make_image();
    const File stm32 = test::make_stm32_file();
    for (std::size_t length = 0; length <= 400; ++length) {
        const auto first = [length](const File& file) { return std::span(file).first(length); };
        CAPTURE(length);
        CHECK(check_file(first(good), kUnit).fault == (length < kDescribed ? FileFault::NotFirmware : FileFault::Cut));
        CHECK(check_file(first(stm32), kUnit).fault == (length < 8 ? FileFault::NotFirmware : FileFault::Stm32));
    }
}

TEST_CASE("update file: cut at any place") {
    const File good = made([](ImageRecipe& recipe) { recipe.code_bytes = 1000; });
    for (std::size_t length = 288; length < good.size(); ++length) {
        CHECK(check_file(std::span(good).first(length), kUnit).fault == FileFault::Cut);
    }
}

/// What a wrong byte of the header may be taken for.
bool is_right_for(std::size_t place, FileFault fault) {
    switch (place) {
        case 0:
            return fault == FileFault::NotFirmware;
        case 1:  // number of segments
            return fault == FileFault::Damaged || fault == FileFault::Cut;
        case 12:
        case 13:
            return fault == FileFault::Chip;
        case 15:  // revisions
        case 16:
        case 17:
        case 18:
            return fault == FileFault::Chip || fault == FileFault::Damaged;
        case 23:
            return fault == FileFault::NoSum;
        default:
            return fault == FileFault::Damaged;
    }
}

TEST_CASE("update file: every byte of the header with every other value") {
    File file = made([](ImageRecipe& recipe) { recipe.code_bytes = 1000; });
    for (std::size_t place = 0; place < 24; ++place) {
        const std::uint8_t right = file[place];
        for (unsigned change = 1; change < 256; ++change) {
            file[place] = static_cast<std::uint8_t>(right ^ change);
            CAPTURE(place);
            CAPTURE(change);
            CHECK(is_right_for(place, fault_of(file)));
        }
        file[place] = right;
    }
    CHECK(fault_of(file) == FileFault::None);
}

TEST_CASE("update file: 1000 random changed bits, none is accepted") {
    std::mt19937 random(8);
    File file = make_image();
    for (int i = 0; i < 1000; ++i) {
        const std::size_t bit = random() % (file.size() * 8);
        const auto mask = static_cast<std::uint8_t>(1U << (bit % 8));
        file[bit / 8] ^= mask;
        CAPTURE(bit);
        CHECK(fault_of(file) != FileFault::None);
        file[bit / 8] ^= mask;
    }
    CHECK(fault_of(file) == FileFault::None);
}

TEST_CASE("update file: what ESP-IDF would refuse only after the slot is written, although the SHA-256 is right") {
    CHECK(fault_of(made([](ImageRecipe& recipe) { recipe.segments = 0; })) == FileFault::Damaged);
    CHECK(fault_of(made([](ImageRecipe& recipe) { recipe.segments = 17; })) == FileFault::Damaged);
    CHECK(fault_of(made([](ImageRecipe& recipe) { recipe.code_bytes = 1001; })) == FileFault::Damaged);
    CHECK(fault_of(made([](ImageRecipe& recipe) { recipe.mapped_shift = 4; })) == FileFault::Damaged);
    CHECK(fault_of(made([](ImageRecipe& recipe) { recipe.mapped_shift = 0x10000; })) == FileFault::None);
    CHECK(fault_of(made([](ImageRecipe& recipe) { recipe.sum_change = 1; })) == FileFault::Damaged);
}

TEST_CASE("update file: lengths that would lead around the end of the numbers") {
    File file = make_image();
    for (const std::uint32_t length : {0xFFFFFFFCU, 0xFFFFFFE0U, 0x01000000U, 0x00FFFFFCU}) {
        for (std::size_t i = 0; i < 4; ++i) {
            file[28 + i] = static_cast<std::uint8_t>(length >> (8 * i));
        }
        CHECK(fault_of(file) == (length < 0x01000000U ? FileFault::Cut : FileFault::Damaged));
    }
}

TEST_CASE("update file: revisions of the chip, as ESP-IDF compares them") {
    const auto fault_on = [](const Thermostat& thermostat, auto&& change) {
        return check_file(made(change), thermostat).fault;
    };
    constexpr Thermostat kCompatible = {.slot_bytes = 3997696,
                                        .chip = {.value = 200, .newest_counts = false},
                                        .efuse_block = {.value = 0},
                                        .number = {}};
    CHECK(fault_on(kUnit, [](ImageRecipe& recipe) { recipe.oldest_chip = 2; }) == FileFault::None);
    CHECK(fault_on(kUnit, [](ImageRecipe& recipe) { recipe.oldest_chip = 3; }) == FileFault::Chip);
    CHECK(fault_on(kUnit, [](ImageRecipe& recipe) { recipe.newest_chip = 2; }) == FileFault::None);
    CHECK(fault_on(kUnit, [](ImageRecipe& recipe) { recipe.newest_chip = 1; }) == FileFault::Chip);
    CHECK(fault_on(kUnit, [](ImageRecipe& recipe) { recipe.newest_chip = 0; }) == FileFault::None);
    CHECK(fault_on(kUnit, [](ImageRecipe& recipe) { recipe.newest_chip = 0xFFFF; }) == FileFault::None);
    CHECK(fault_on(kUnit, [](ImageRecipe& recipe) { recipe.oldest_block = 104; }) == FileFault::Chip);
    CHECK(fault_on(kUnit, [](ImageRecipe& recipe) { recipe.oldest_block = 0xFFFF; }) == FileFault::None);
    CHECK(fault_on(kUnit, [](ImageRecipe& recipe) { recipe.newest_block = 102; }) == FileFault::Chip);
    CHECK(fault_on(kCompatible, [](ImageRecipe&) {}) == FileFault::None);
}

TEST_CASE("update file: the date in the compiler's words, or in others") {
    const auto built = [](const char* date, const char* time) {
        ImageRecipe recipe;
        recipe.date = date;
        recipe.time = time;
        return std::string(check_file(make_image(recipe), kUnit).facts.built.view());
    };
    CHECK(built("Jan  9 2027", "08:05:59") == "2027-01-09 08:05");
    CHECK(built("Foo 29 2026", "18:20:05") == "Foo 29 2026 18:20:05");
    CHECK(built("anF 29 2026", "18:20:05") == "anF 29 2026 18:20:05");
    CHECK(built("Dec 29 26", "18:20:05") == "Dec 29 26 18:20:05");
    CHECK(built("", "18:20:05") == "18:20:05");
    CHECK(built("Dec 29", "") == "Dec 29");
    CHECK(built("0123456789abcdef", "0123456789abcdef") == "0123456789abcdef 0123456789abcdef");
}

TEST_CASE("update file: a name in full length and with characters that nobody can read") {
    ImageRecipe recipe;
    recipe.version = std::string(32, 'v');
    CHECK(check_file(make_image(recipe), kUnit).facts.version.view() == std::string(32, 'v'));
    recipe.version = "1.0\n\x7F\xC3";
    CHECK(check_file(make_image(recipe), kUnit).facts.version.view() == "1.0???");
}

TEST_CASE("update file: what is a file for the STM32") {
    CHECK(fault_of(test::make_stm32_file(0x20000000, 0x08000001)) == FileFault::Stm32);
    CHECK(fault_of(test::make_stm32_file(0x2003FFFF, 0x0801FFFF)) == FileFault::Stm32);
    CHECK(fault_of(test::make_stm32_file(0x20004B50, 0x08000101)) == FileFault::Stm32);  // begins as a ZIP file does
    CHECK(fault_of(test::make_stm32_file(0x20040000, 0x08000101)) == FileFault::NotFirmware);
    CHECK(fault_of(test::make_stm32_file(0x1FFFFFFF, 0x08000101)) == FileFault::NotFirmware);
    CHECK(fault_of(test::make_stm32_file(0x20005000, 0x08000100)) == FileFault::NotFirmware);
    CHECK(fault_of(test::make_stm32_file(0x20005000, 0x08020001)) == FileFault::NotFirmware);
    CHECK(fault_of(test::make_stm32_file(0x20005000, 0x07FFFFFF)) == FileFault::NotFirmware);

    CHECK(check_chip_file(test::make_stm32_file()) == ChipFileFault::None);
    CHECK(check_chip_file(make_image()) == ChipFileFault::Esp32);
    CHECK(check_chip_file(File(500, '<')) == ChipFileFault::Other);
    CHECK(check_chip_file({}) == ChipFileFault::Other);
}

}  // namespace
}  // namespace ot3::update
