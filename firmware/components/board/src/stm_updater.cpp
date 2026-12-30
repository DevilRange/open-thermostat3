#include "ot3/board/stm_updater.h"

#include <esp_log.h>

#include <algorithm>
#include <array>
#include <functional>
#include <numeric>
#include <optional>
#include <ranges>

namespace ot3::board {
namespace {

constexpr const char* kTag = "stm-update";
constexpr std::uint8_t kSynchronise = 0x7F;
constexpr std::uint8_t kAcknowledge = 0x79;
constexpr std::uint8_t kGetCommands = 0x00;
constexpr std::uint8_t kGetVersion = 0x01;
constexpr std::uint8_t kGetChip = 0x02;
constexpr std::uint8_t kReadMemory = 0x11;
constexpr std::uint8_t kWriteMemory = 0x31;
constexpr std::uint8_t kErase = 0x43;
constexpr std::uint8_t kEraseExtended = 0x44;
constexpr std::uint32_t kFlashStart = 0x0800'0000;
constexpr std::size_t kPageBytes = 128;
constexpr std::size_t kMostBytesShortErase = 256 * kPageBytes;  // that command has one byte for the page
constexpr std::size_t kBlockBytes = 256;
constexpr std::uint8_t kBlockLength = kBlockBytes - 1;  // the boot loader counts from 0
constexpr std::size_t kShortAnswerBytes = 5;            // acknowledge, count, two bytes, acknowledge

using Block = std::array<std::uint8_t, kBlockBytes>;

std::uint8_t checksum(std::span<const std::uint8_t> bytes, std::uint8_t start = 0) {
    return std::accumulate(bytes.begin(), bytes.end(), start, std::bit_xor<std::uint8_t>{});
}

/// The next block of the program; zeros after its end.
Block block_at(std::span<const std::uint8_t> program, std::size_t offset) {
    Block block{};
    std::ranges::copy(program.subspan(offset, std::min(kBlockBytes, program.size() - offset)), block.begin());
    return block;
}

bool is_acknowledged() {
    std::array<std::uint8_t, 1> answer{};
    const auto read = StmLink::read_from_boot_loader(answer);
    return !read.empty() && read.front() == kAcknowledge;
}

bool command(std::uint8_t code) {
    StmLink::write_to_boot_loader(std::array{code, static_cast<std::uint8_t>(~code)});
    return is_acknowledged();
}

bool send_address(std::uint32_t address) {
    constexpr unsigned kBitsPerByte = 8;
    std::array<std::uint8_t, sizeof(address) + 1> message{};  // the highest byte first, the checksum at the end
    const auto bytes = std::span(message).first<sizeof(address)>();
    for (std::uint8_t& byte : std::views::reverse(bytes)) {
        byte = static_cast<std::uint8_t>(address);
        address >>= kBitsPerByte;
    }
    message.back() = checksum(bytes);
    StmLink::write_to_boot_loader(message);
    return is_acknowledged();
}

bool synchronise() {
    StmLink::write_to_boot_loader(std::array{kSynchronise});
    if (is_acknowledged()) {
        return true;
    }
    // It answers a second synchronisation with an error, but knows its commands.
    StmLink::write_to_boot_loader(std::array{kGetChip, static_cast<std::uint8_t>(~kGetChip)});
    return is_acknowledged();
}

/// Whether the boot loader wants the long command for erasing; nothing if it does not answer.
std::optional<bool> wants_long_erase() {
    constexpr std::size_t kMostCommandBytes = 15;
    constexpr std::size_t kHeadBytes = 3;  // acknowledge, count, version of the boot loader
    std::array<std::uint8_t, kMostCommandBytes> commands{};
    StmLink::write_to_boot_loader(std::array{kGetCommands, static_cast<std::uint8_t>(~kGetCommands)});
    const auto list = StmLink::read_from_boot_loader(commands);
    if (list.size() <= kHeadBytes || list.front() != kAcknowledge) {
        return std::nullopt;
    }
    const bool extended = std::ranges::find(list.subspan(kHeadBytes), kEraseExtended) != list.end();
    std::array<std::uint8_t, kShortAnswerBytes> version{};
    StmLink::write_to_boot_loader(std::array{kGetVersion, static_cast<std::uint8_t>(~kGetVersion)});
    static_cast<void>(StmLink::read_from_boot_loader(version));
    std::array<std::uint8_t, kShortAnswerBytes> chip{};
    StmLink::write_to_boot_loader(std::array{kGetChip, static_cast<std::uint8_t>(~kGetChip)});
    static_cast<void>(StmLink::read_from_boot_loader(chip));
    ESP_LOGI(kTag, "boot loader %02x, chip %02x%02x", version[1], chip[2], chip[3]);
    return extended;
}

bool erase(std::uint16_t page, bool with_long_command) {
    constexpr std::uint16_t kByte = 0x100;
    const auto high = static_cast<std::uint8_t>(page / kByte);
    const auto low = static_cast<std::uint8_t>(page % kByte);
    if (with_long_command) {
        const std::array<std::uint8_t, 4> one_page{0, 0, high, low};
        if (!command(kEraseExtended)) {
            return false;
        }
        StmLink::write_to_boot_loader(std::array{one_page[0], one_page[1], high, low, checksum(one_page)});
        return is_acknowledged();
    }
    if (!command(kErase)) {
        return false;
    }
    StmLink::write_to_boot_loader(std::array{std::uint8_t{0}, low, low});
    return is_acknowledged();
}

bool write_block(std::uint32_t address, std::span<const std::uint8_t> content) {
    if (!command(kWriteMemory) || !send_address(address)) {
        return false;
    }
    StmLink::write_to_boot_loader(std::array{kBlockLength});
    StmLink::write_to_boot_loader(content);
    StmLink::write_to_boot_loader(std::array{checksum(content, kBlockLength)});
    return is_acknowledged();
}

bool block_is(std::uint32_t address, std::span<const std::uint8_t> content) {
    if (!command(kReadMemory) || !send_address(address)) {
        return false;
    }
    StmLink::write_to_boot_loader(std::array{kBlockLength, static_cast<std::uint8_t>(~kBlockLength)});
    std::array<std::uint8_t, 1 + kBlockBytes> answer{};
    const auto read = StmLink::read_from_boot_loader(answer);
    return read.size() == answer.size() && read.front() == kAcknowledge && std::ranges::equal(read.subspan(1), content);
}

bool write_and_compare(std::span<const std::uint8_t> program) {
    if (!synchronise()) {
        return false;
    }
    const std::optional<bool> long_erase = wants_long_erase();
    const bool can_erase = long_erase.has_value() && (*long_erase || program.size() <= kMostBytesShortErase);
    if (!can_erase) {
        return false;  // before the first page is gone
    }
    for (std::size_t offset = 0; offset < program.size(); offset += kPageBytes) {
        if (!erase(static_cast<std::uint16_t>(offset / kPageBytes), *long_erase)) {
            return false;
        }
    }
    for (std::size_t offset = 0; offset < program.size(); offset += kBlockBytes) {
        if (!write_block(kFlashStart + static_cast<std::uint32_t>(offset), block_at(program, offset))) {
            return false;
        }
    }
    for (std::size_t offset = 0; offset < program.size(); offset += kBlockBytes) {
        if (!block_is(kFlashStart + static_cast<std::uint32_t>(offset), block_at(program, offset))) {
            return false;
        }
    }
    return true;
}

}  // namespace

StmUpdater::Result StmUpdater::install(std::span<const std::uint8_t> program) {
    constexpr std::uint32_t kLongestWakeMs = 200;  // of the display, which needs about 121 ms
    if (program.empty() || program.size() > kMostBytes) {
        return Result::WrongSize;
    }
    const Lock::Use lines = link_.lines().take_within(kLongestWakeMs);
    if (!lines) {
        return Result::Busy;
    }
    const Lock::Use receiver = link_.receiver().take();  // a running receive() still uses the driver that goes now
    link_.enter_boot_loader();
    const bool done = write_and_compare(program);
    link_.leave_boot_loader();
    ESP_LOGI(kTag, "%u bytes, %s", static_cast<unsigned>(program.size()), done ? "written and compared" : "failed");
    return done ? Result::Installed : Result::Failed;
}

}  // namespace ot3::board
