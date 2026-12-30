// A storage area with its real bytes, kept by the storage library of the build for the house (ESP-IDF 5.5.7 with
// Espressif's repair, B166). For moving_main.cpp: here a full area refuses what it refuses on the unit, and every
// change of the flash is noted, so that the power can be cut at each of them.
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace ot3::test {

using AreaBytes = std::vector<std::uint8_t>;

/// An entry as sim::FlashEntry has it: b = u8, i = i32, u = u32, l = i64, s = text with its zero, x = blob.
struct AreaEntry {
    std::string space;
    std::string key;
    char type = 0;
    AreaBytes content;
};

/// One change of the flash. An erase has no bytes.
struct FlashChange {
    std::size_t number = 0;  ///< counts over all areas: the order in which they happened
    std::size_t at = 0;
    std::size_t size = 0;
    AreaBytes written;
};

class RealArea {
public:
    /// Starts the library on these bytes. That alone may change some: it ends what a power cut has interrupted.
    explicit RealArea(AreaBytes content);
    ~RealArea();
    RealArea(const RealArea&) = delete;
    RealArea& operator=(const RealArea&) = delete;

    /// Error numbers of ESP-IDF, 0 for success.
    [[nodiscard]] int start_error() const { return start_error_; }
    [[nodiscard]] int open(const std::string& space);
    [[nodiscard]] int write(const std::string& space, char type, const std::string& key, const void* content,
                            std::size_t size);
    [[nodiscard]] int erase(const std::string& space, const std::string& key);
    [[nodiscard]] int erase_all(const std::string& space);

    [[nodiscard]] std::vector<AreaEntry> entries();
    [[nodiscard]] const AreaBytes& content() const;
    [[nodiscard]] const std::vector<FlashChange>& changes() const;

private:
    struct Library;
    std::unique_ptr<Library> library_;
    int start_error_ = 0;
};

}  // namespace ot3::test
