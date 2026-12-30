// A file of the vendor heats only in the unit whose number it carries (F08, section 7, point 3). All numbers here are
// invented.
#include <doctest/doctest.h>

#include <algorithm>

#include "firmware_image.h"
#include "ot3/update/firmware_file.h"

namespace ot3::update {
namespace {

using test::File;

constexpr UnitNumber kOwn = {0x02, 0x00, 0x5E, 0x10, 0x20, 0x31};

File place(const UnitNumber& number) {
    File bytes = {0x23, 0x40, 0x29};
    bytes.insert(bytes.end(), number.begin(), number.end());
    bytes.insert(bytes.end(), {0x67, 0x3F, 0x24});
    return bytes;
}

/// A vendor's file with the bytes at a place of its second segment.
File vendor_file(const File& bytes, std::size_t at = 101, std::string_view project = test::kVendorsProject) {
    test::ImageRecipe recipe;
    recipe.project = project;
    std::ranges::copy(bytes, recipe.internal.begin() + static_cast<std::ptrdiff_t>(at));
    return test::make_image(recipe);
}

FileFault fault_of(const File& file, const UnitNumber& number = kOwn, std::size_t step = 4096) {
    FileCheck check(file, {.slot_bytes = 3997696, .chip = {}, .efuse_block = {}, .number = number});
    while (!check.advance(step)) {
    }
    return check.report().fault;
}

TEST_CASE("vendor's file: only with exactly the number of this unit") {
    CHECK(fault_of(vendor_file(place(kOwn))) == FileFault::None);
    CHECK(fault_of(vendor_file(place({}))) == FileFault::Unit);
    CHECK(fault_of(vendor_file(place({0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}))) == FileFault::Unit);
    UnitNumber reversed = kOwn;
    std::ranges::reverse(reversed);
    CHECK(fault_of(vendor_file(place(reversed))) == FileFault::Unit);
    for (std::size_t bit = 0; bit < 48; ++bit) {
        UnitNumber other = kOwn;
        other[bit / 8] ^= static_cast<std::uint8_t>(1U << (bit % 8));
        CHECK(fault_of(vendor_file(place(other))) == FileFault::Unit);
    }
}

TEST_CASE("vendor's file: an empty one is refused also if the number of this unit is not known") {
    CHECK(fault_of(vendor_file(place({})), {}) == FileFault::Unit);
    CHECK(fault_of(vendor_file(place(kOwn)), {}) == FileFault::Unit);
}

TEST_CASE("vendor's file: the place exactly once and complete") {
    const File right = place(kOwn);
    for (const UnitNumber& first : {kOwn, UnitNumber{}}) {
        File twice = place(first);
        twice.insert(twice.end(), right.begin(), right.end());
        CHECK(fault_of(vendor_file(twice)) == FileFault::Unit);
    }
    for (std::size_t length = 0; length < right.size(); ++length) {
        CHECK(fault_of(vendor_file(File(right.begin(), right.begin() + static_cast<std::ptrdiff_t>(length)))) ==
              FileFault::Unit);
    }
    for (const std::size_t wrong : {0U, 1U, 2U, 9U, 10U, 11U}) {
        File changed = right;
        changed[wrong] ^= 1;
        CHECK(fault_of(vendor_file(changed)) == FileFault::Unit);
    }
}

TEST_CASE("vendor's file: a beginning without its end does not hide the right place") {
    File bytes = {0x23, 0x40, 0x23, 0x40, 0x29, 0x23};
    const File right = place(kOwn);
    bytes.insert(bytes.end(), right.begin(), right.end());
    CHECK(fault_of(vendor_file(bytes)) == FileFault::None);
}

TEST_CASE("vendor's file: found at any place, also across the border of two steps") {
    for (std::size_t at = 0; at <= 388; ++at) {
        CAPTURE(at);
        const File file = vendor_file(place(kOwn), at);
        CHECK(fault_of(file, kOwn, 64) == FileFault::None);
        CHECK(fault_of(file, kOwn, 7) == FileFault::None);
    }
}

TEST_CASE("our own file needs no number, and may contain one") {
    CHECK(fault_of(vendor_file({}, 0, "open_thermostat3")) == FileFault::None);
    CHECK(fault_of(vendor_file(place({}), 0, "open_thermostat3")) == FileFault::None);
}

}  // namespace
}  // namespace ot3::update
