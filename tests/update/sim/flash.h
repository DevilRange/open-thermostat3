// The flash of the thermostat on the PC. The power can be cut at any single change.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <set>
#include <span>
#include <vector>

namespace ot3::test {

/// Thrown at the change at which the power goes.
struct PowerCut {};

/// What the interrupted change leaves behind.
enum class Remains : std::uint8_t {
    Nothing,  ///< as before
    Half,     ///< the first half is done
    Garbage,  ///< done, but the bits are random
};

class Flash {
public:
    static constexpr std::size_t kBytes = std::size_t{8} * 1024 * 1024;
    static constexpr std::size_t kSectorBytes = 4096;
    static constexpr std::size_t kPageBytes = 256;

    /// Each erased sector and each written page is one change. False: the flash is broken there.
    [[nodiscard]] bool erase(std::size_t address, std::size_t length);
    [[nodiscard]] bool write(std::size_t address, std::span<const std::uint8_t> data);
    [[nodiscard]] std::span<const std::uint8_t> read(std::size_t address, std::size_t length) const {
        return std::span(bytes_).subspan(address, length);
    }

    /// A change that is made completely or not at all, as the library of the settings (NVS) makes it.
    [[nodiscard]] bool change_atomically(const std::function<void()>& apply);

    /// A damaged length can lead behind the end; the driver of the chip refuses that too.
    [[nodiscard]] static bool lies_within(std::size_t address, std::size_t length) {
        return address <= kBytes && length <= kBytes - address;
    }

    /// Puts bytes there without counting, as a USB cable would.
    void place(std::size_t address, std::span<const std::uint8_t> data);

    /// The power goes at the change with this number, counted from now on.
    void cut_power_at(std::size_t change, Remains remains);
    /// From this change on nothing can be written any more.
    void break_at(std::size_t change);
    void repair();
    [[nodiscard]] std::size_t changes() const { return changes_; }

    /// Remembers the content; rewind() brings it back, power and flash are good again.
    void remember();
    void rewind();

private:
    enum class Fate : std::uint8_t { Done, Refused };

    [[nodiscard]] Fate change(std::size_t address, std::span<const std::uint8_t> now);
    void touch(std::size_t address);

    std::vector<std::uint8_t> bytes_ = std::vector<std::uint8_t>(kBytes, 0xFF);
    std::vector<std::uint8_t> remembered_ = bytes_;
    std::set<std::size_t> touched_;  ///< sectors that differ from the remembered content
    std::size_t changes_ = 0;
    std::optional<std::size_t> cut_at_;
    std::optional<std::size_t> broken_from_;
    Remains remains_ = Remains::Nothing;
};

}  // namespace ot3::test
