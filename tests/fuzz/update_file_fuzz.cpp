// Any bytes as a firmware file. The SHA-256 of the input is made right first, otherwise nothing gets past it.
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>

#include "accepted.h"
#include "firmware_image.h"
#include "fuzz_check.h"
#include "ot3/update/file_refusal.h"
#include "ot3/update/firmware_file.h"

namespace {

using namespace ot3::update;
using ot3::test::Accepted;
using ot3::test::check_file;
using ot3::test::check_head;
using ot3::test::File;
using ot3::test::require;

Accepted image_accepted("changed image accepted");
Accepted chip_file_accepted("file for the STM32 accepted");

constexpr Thermostat kUnit = {
    .slot_bytes = 60000, .chip = {.value = 2}, .efuse_block = {.value = 103}, .number = {2, 0, 0, 0, 0, 1}};

void check(std::span<const std::uint8_t> file) {
    const FileReport report = check_file(file, kUnit);
    const FileReport early = check_head(file.first(std::min(file.size(), kHeadBytes)), file.size(), kUnit);
    require(early.fault == (report.fault <= FileFault::NoSum ? report.fault : FileFault::None));
    require((report.fault == FileFault::None) == (report.facts.size != 0));
    require(report.facts.size <= file.size());
    if (report.fault != FileFault::None) {
        require(refusal_of(report, kUnit.slot_bytes).text.view().ends_with(" Nothing was changed."));
        return;
    }
    image_accepted.count_if(true);
    Sha256 sha;
    sha.add(file.first(report.facts.size - kDigestBytes));
    require(std::ranges::equal(sha.finish(), file.subspan(report.facts.size - kDigestBytes, kDigestBytes)));
    require(check_file(file.first(report.facts.size), kUnit).fault == FileFault::None);
    require(check_file(file.first(report.facts.size - 1), kUnit).fault == FileFault::Cut);
}

/// The input laid over a good file: two bytes for the place, one for the value.
File laid_over(std::span<const std::uint8_t> input) {
    ot3::test::ImageRecipe recipe;
    recipe.code_bytes = 64;
    File file = ot3::test::make_image(recipe);
    file.resize(file.size() - kDigestBytes);
    for (std::size_t i = 0; i + 2 < input.size(); i += 3) {
        file[(input[i] * 256U + input[i + 1]) % file.size()] = input[i + 2];
    }
    ot3::test::put_digest(file);
    return file;
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::span input(data, size);
    check(input);
    check(laid_over(input));
    chip_file_accepted.count_if(check_chip_file(input) == ChipFileFault::None);
    return 0;
}
