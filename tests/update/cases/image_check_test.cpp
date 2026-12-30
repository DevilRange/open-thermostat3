// Our check of a file against ESP-IDF's own check of a slot: what ours accepts is accepted there, and the other way
// round.
#include <doctest/doctest.h>

#include <random>

#include "firmware_image.h"
#include "ot3/update/firmware_file.h"
#include "sim/unit.h"

namespace ot3::test {
namespace {

using update::FileFault;

FileFault our_answer(const Unit& unit, const File& file) {
    return check_file(file, {.slot_bytes = Unit::kSlotBytes,
                             .chip = {.value = static_cast<std::uint16_t>(unit.chip_revision)},
                             .efuse_block = {.value = static_cast<std::uint16_t>(unit.block_revision)},
                             .number = {}})
        .fault;
}

/// What we also refuse although ESP-IDF would start it: another project, no SHA-256, another unit, no description.
bool is_only_ours(FileFault fault) {
    return fault == FileFault::Project || fault == FileFault::NoSum || fault == FileFault::Unit ||
           fault == FileFault::NotFirmware;
}

struct Count {
    int accepted = 0;
    int refused = 0;
    int only_ours = 0;
};

void compare(Unit& unit, const File& file, Count& count) {
    unit.flash.place(Unit::kSlots[1], file);
    const FileFault ours = our_answer(unit, file);
    CAPTURE(static_cast<int>(ours));
    if (!idf_accepts(1)) {
        CHECK(ours != FileFault::None);
        ++count.refused;
    } else if (ours == FileFault::None) {
        ++count.accepted;
    } else {
        CHECK(is_only_ours(ours));
        ++count.only_ours;
    }
    unit.flash.rewind();
}

ImageRecipe small_recipe(std::mt19937& random) {
    ImageRecipe recipe;
    recipe.code_bytes = 4 * (random() % 100);
    recipe.internal = File(4 * (random() % 20));
    return recipe;
}

TEST_CASE("our check and ESP-IDF's: good files of many sizes") {
    Unit unit;
    std::mt19937 random(1);
    Count count;
    for (int i = 0; i < 500; ++i) {
        compare(unit, make_image(small_recipe(random)), count);
    }
    CHECK(count.accepted == 500);
}

TEST_CASE("our check and ESP-IDF's: one to four changed bytes, the SHA-256 made right again") {
    Unit unit;
    std::mt19937 random(2);
    Count count;
    for (int i = 0; i < 20000; ++i) {
        File file = make_image(small_recipe(random));
        file.resize(file.size() - update::kDigestBytes);
        const std::size_t last = random() % 2 == 0 ? 24 + 8 : file.size();  // half of them only in the header
        for (std::size_t changes = 1 + random() % 4; changes > 0; --changes) {
            file[1 + random() % (last - 1)] = static_cast<std::uint8_t>(random() % 3 == 0 ? random() % 20 : random());
        }
        put_digest(file);
        compare(unit, file, count);
    }
    MESSAGE("accepted ", count.accepted, ", refused by both ", count.refused, ", only by us ", count.only_ours);
    CHECK(count.accepted > 1000);
    CHECK(count.refused > 1000);
}

TEST_CASE("our check and ESP-IDF's: damaged and cut files as they come") {
    Unit unit;
    std::mt19937 random(3);
    Count count;
    for (int i = 0; i < 10000; ++i) {
        File file = make_image(small_recipe(random));
        if (random() % 2 == 0) {
            file[random() % file.size()] ^= static_cast<std::uint8_t>(1U << (random() % 8));
        } else {
            file.resize(random() % file.size());
        }
        if (!file.empty()) {
            compare(unit, file, count);
        }
    }
    CHECK(count.accepted == 0);
    CHECK(count.refused > 9000);
}

TEST_CASE("our check and ESP-IDF's: revisions of the chip and its eFuse block") {
    Unit unit;
    Count count;
    for (const unsigned revision : {0U, 1U, 2U, 99U, 100U, 101U, 199U, 200U}) {
        for (const unsigned limit : {0U, 1U, 2U, 99U, 100U, 101U, 199U, 200U, 0xFFFFU}) {
            for (int which = 0; which < 4; ++which) {
                ImageRecipe recipe;
                recipe.newest_chip = 0;
                recipe.newest_block = 0;
                const std::array<std::uint16_t*, 4> fields = {&recipe.oldest_chip, &recipe.newest_chip,
                                                              &recipe.oldest_block, &recipe.newest_block};
                *fields.at(static_cast<std::size_t>(which)) = static_cast<std::uint16_t>(limit);
                (which < 2 ? unit.chip_revision : unit.block_revision) = revision;
                compare(unit, make_image(recipe), count);
            }
        }
    }
    CHECK(count.accepted > 50);
    CHECK(count.refused > 50);
}

}  // namespace
}  // namespace ot3::test
