#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace ot3::sim {

/// The boot loader in the ROM of the STM32, after ST's application note AN3155, as far as an update needs it.
class StmBootLoader {
public:
    struct Answer {
        double after_ms = 0.0;
        std::vector<std::uint8_t> bytes;
    };

    /// What it says to these bytes; nothing while it waits for more.
    [[nodiscard]] Answer receive(std::span<const std::uint8_t> bytes);
    /// The flash of the STM32 from its first address on; erased cells are 0xFF.
    [[nodiscard]] const std::vector<std::uint8_t>& flash() const { return flash_; }

    void set_short_erase() { short_erase_ = true; }
    /// It answers, but takes no command, as a chip that is protected.
    void refuse_commands() { refuses_ = true; }
    /// A worn cell of the flash: it stays erased, and the boot loader acknowledges the block all the same.
    void wear_out(std::size_t cell) { worn_cell_ = cell; }

private:
    enum class Expects { Synchronisation, Command, ErasePage, WriteAddress, WriteContent, ReadAddress, ReadCount };

    [[nodiscard]] std::uint8_t erase_command() const { return short_erase_ ? 0x43 : 0x44; }
    [[nodiscard]] Answer command(std::uint8_t code);
    [[nodiscard]] Answer erase_page();
    [[nodiscard]] Answer write_content();
    [[nodiscard]] Answer read_content();
    [[nodiscard]] Answer address_for(Expects next);

    Expects expects_ = Expects::Synchronisation;
    std::vector<std::uint8_t> received_;
    std::size_t address_ = 0;
    bool short_erase_ = false;
    bool refuses_ = false;
    std::optional<std::size_t> worn_cell_;
    std::vector<std::uint8_t> flash_ = std::vector<std::uint8_t>(65'536, 0xA5);
};

}  // namespace ot3::sim
