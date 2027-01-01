// `/fw-upload-stm` from the request to the simulated boot loader of the STM32: the page hears what has really happened
// (B26, B112).
#include "chip_upload.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

#include "ot3/room_side.h"
#include "scenarios.h"
#include "sim/board.h"
#include "sim/kernel.h"
#include "sim/trace.h"
#include "unit_side.h"
#include "update_part.h"

namespace {

using ot3::network::Answer;
using ot3::network::ChipUpload;
using ot3::update::LockHolder;

/// The application, as far as an update of the STM32 needs it.
struct Application {
    ot3::settings::Settings values;
    ot3::app::SettingsPart settings{values, {}};
    ot3::network::Network network;
    ot3::app::RestartRequest restart;
    ot3::app::PlanPart plan{values, settings.places(), {}};
    ot3::app::BluetoothPart bluetooth;
    ot3::app::ScreenActions actions{settings, plan, network, bluetooth, restart};
    ot3::board::I2cBus bus;
    ot3::board::StmLink stm{{}};
    std::optional<ot3::screen::Screen> pages;
    ot3::display::Display display{bus, stm, actions, {}, pages, {}};
    ot3::RoomSide room{ot3::firmware_deviations()};
    ot3::app::BoilerPart boiler;
    ot3::app::UpdatePart update;
    ot3::app::ChipRestartPart chip_restart{{}};
    ot3::app::UnitSide side{{
        .settings = &settings,
        .room = &room,
        .screen = &actions,
        .restart = &restart,
        .display = &display,
        .stm = &stm,
        .boiler = &boiler,
        .plan = &plan,
        .update = &update,
        .chip_restart = &chip_restart,
        .network = &network,
        .bluetooth = &bluetooth,
    }};
};

struct Uploaded {
    std::optional<Answer> answer;
    LockHolder holder_afterwards = LockHolder::Stm32;
    bool sends_afterwards = false;
    std::vector<std::uint8_t> flash;
};

enum class Chip : std::uint8_t { Works, Refuses, Silent, FallsSilent };

/// `worn_cell`: a place in the flash of the chip that cannot be written.
Uploaded upload(Chip chip, std::optional<std::size_t> worn_cell = std::nullopt) {
    Uploaded result;
    ot3::sim::Trace trace;
    ot3::sim::Kernel kernel(trace);
    ot3::sim::Board board(kernel);
    std::unique_ptr<Application> application;
    if (chip == Chip::Refuses) {
        board.refuse_stm32_commands();
    } else if (chip == Chip::Silent) {
        board.disconnect_stm32();
    }
    if (worn_cell.has_value()) {
        board.wear_out_stm32(*worn_cell);
    }
    kernel.start_main([&] {
        application = std::make_unique<Application>();
        application->stm.start();
        const std::vector<std::uint8_t> program = ot3::device_test::stm32_program();
        const std::vector<char> file(program.begin(), program.end());
        {
            ChipUpload request(application->side);
            result.answer = request.begin({
                .sender = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xFF, 192, 168, 1, 20},
                .host = "192.168.1.30",
                .origin = {},
                .content_type = {},
                .length = file.size(),
                .is_in_setup = false,
            });
            if (!result.answer.has_value()) {
                result.answer = request.install(file);
            }
        }
        result.holder_afterwards = application->side.update_lock().holder();
        result.sends_afterwards = application->stm.send(std::vector<std::uint8_t>{0xA0, 0x60});
        kernel.end_task();
    });
    if (chip == Chip::FallsSilent) {
        const std::vector<std::uint8_t> program = ot3::device_test::stm32_program();
        const auto has_first_block = [&] {
            constexpr std::ptrdiff_t kBlockBytes = 256;
            return std::equal(program.begin(), program.begin() + kBlockBytes, board.stm32_program().begin());
        };
        for (std::uint32_t now_ms = 0; !has_first_block() && now_ms < 60'000; ++now_ms) {
            kernel.run_until(now_ms);
        }
        board.disconnect_stm32();
    }
    kernel.run_until(60'000);
    result.flash = board.stm32_program();
    return result;
}

}  // namespace

TEST_CASE("an upload for the STM32: success only if the chip has the program") {
    const Uploaded good = upload(Chip::Works);
    REQUIRE(good.answer.has_value());
    CHECK(good.answer->status == 200);
    CHECK(good.answer->text == "File uploaded successfully");
    const std::vector<std::uint8_t> program = ot3::device_test::stm32_program();
    CHECK(std::equal(program.begin(), program.end(), good.flash.begin()));

    for (const Chip chip : {Chip::Refuses, Chip::Silent, Chip::FallsSilent}) {
        CAPTURE(static_cast<int>(chip));
        const Uploaded failed = upload(chip);
        REQUIRE(failed.answer.has_value());
        CHECK(failed.answer->status == 500);
        CHECK(failed.answer->text == "The co-processor could not be written. Upload the file again.");
        CHECK_FALSE(std::equal(program.begin(), program.end(), failed.flash.begin()));
        CHECK(failed.holder_afterwards == LockHolder::Nobody);  // the user can try again
        CHECK(failed.sends_afterwards);
    }
}

TEST_CASE("B26: a chip that takes every block but holds something else afterwards is not reported as updated") {
    const std::vector<std::uint8_t> program = ot3::device_test::stm32_program();
    for (const std::size_t cell : {std::size_t{0}, program.size() - 1}) {  // in the first block and in the last one
        CAPTURE(cell);
        REQUIRE(program[cell] != 0xFF);
        const Uploaded spoiled = upload(Chip::Works, cell);
        std::vector<std::uint8_t> written = program;
        written[cell] = 0xFF;
        CHECK(std::equal(written.begin(), written.end(), spoiled.flash.begin()));  // the rest was written
        REQUIRE(spoiled.answer.has_value());
        CHECK(spoiled.answer->status == 500);
        CHECK(spoiled.answer->text == "The co-processor could not be written. Upload the file again.");
        CHECK(spoiled.holder_afterwards == LockHolder::Nobody);
        CHECK(spoiled.sends_afterwards);
    }
}
