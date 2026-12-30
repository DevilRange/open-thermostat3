// B146: from the boiler's answer to the dial for hot water on the page, through the boiler part and the unit.
#include <doctest/doctest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "cases/boiler_bench.h"
#include "cases/page_bench.h"
#include "ot3/ot_data_id.h"

namespace {

using ot3::device_test::BoilerBench;
using ot3::device_test::PageBench;
using ot3::link::data_id::kDhwBounds;

constexpr std::uint32_t kAllAskedMs = 60'000;        // ID 48 is among the first ones
constexpr std::uint32_t kAllAskedAgainMs = 600'000;  // the slow IDs come round about every 3 minutes

/// The part of the live message about the ends of the dial.
std::string ends(PageBench& page) {
    const std::string text = page.live();
    const std::size_t begin = text.find("\"w_min\"");
    REQUIRE(begin != std::string::npos);
    const std::size_t behind = text.find(',', text.find("\"w_max\"", begin));
    return text.substr(begin, behind - begin);
}

void start_control(BoilerBench& bench) {
    ot3::app::BoilerInput input;
    input.orders.revision = 1;
    bench.part.tell(input);
}

struct Row {
    const char* boiler;
    std::optional<std::uint16_t> told;  ///< upper end in the high byte, lower end in the low one
    std::string_view ends;
    float lowest_c;
    float highest_c;
};
constexpr std::string_view kWhole = R"("w_min":30,"w_max":80)";
constexpr std::array kRows = {
    Row{"does not know ID 48", std::nullopt, kWhole, 30.0F, 80.0F},
    Row{"40 to 55", 0x3728, R"("w_min":40,"w_max":55)", 40.0F, 55.0F},
    Row{"10 to 60, lower than the dial", 0x3C0A, R"("w_min":30,"w_max":60)", 30.0F, 60.0F},
    Row{"45 to 95, higher than the dial", 0x5F2D, R"("w_min":45,"w_max":80)", 45.0F, 80.0F},
    Row{"0 to 0", 0x0000, kWhole, 30.0F, 80.0F},
    Row{"55 to 40, upside down", 0x2837, kWhole, 30.0F, 80.0F},
    Row{"0 to 10, always cold", 0x0A00, kWhole, 30.0F, 80.0F},
    Row{"70 to 80, always hot", 0x5046, kWhole, 30.0F, 80.0F},
    Row{"40 to 120", 0x7828, kWhole, 30.0F, 80.0F},
};

}  // namespace

TEST_CASE("B146: the dial for hot water ends where the boiler does, if its range can be true") {
    for (const Row& row : kRows) {
        CAPTURE(row.boiler);
        BoilerBench::run({}, [&row](BoilerBench& bench) {
            if (row.told.has_value()) {
                bench.values[kDhwBounds] = *row.told;
            } else {
                bench.unknown.insert(kDhwBounds);
            }
            const auto page = std::make_unique<PageBench>(bench.part);
            CHECK(ends(*page) == kWhole);  // nothing asked yet
            start_control(bench);
            bench.work_until(kAllAskedMs);
            CHECK(ends(*page) == row.ends);
            CHECK(page->after("w_target=99") == row.highest_c);
            CHECK(page->after("w_target=1") == row.lowest_c);
            CHECK(page->after("w_target=50.5") == 50.5F);
        });
    }
}

TEST_CASE("B146: the dial follows a boiler that changes its range, but not to one that cannot be true") {
    BoilerBench::run({}, [](BoilerBench& bench) {
        const auto page = std::make_unique<PageBench>(bench.part);
        bench.values[kDhwBounds] = 0x3728;
        start_control(bench);
        bench.work_until(kAllAskedMs);
        CHECK(ends(*page) == R"("w_min":40,"w_max":55)");
        bench.values[kDhwBounds] = 0x4123;
        bench.work_until(kAllAskedMs + kAllAskedAgainMs);
        CHECK(ends(*page) == R"("w_min":35,"w_max":65)");
        bench.values[kDhwBounds] = 0x0000;
        bench.work_until(kAllAskedMs + (2 * kAllAskedAgainMs));
        CHECK(ends(*page) == R"("w_min":35,"w_max":65)");
    });
}
