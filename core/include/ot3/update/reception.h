#pragma once

#include <cstdint>
#include <optional>
#include <span>

#include "ot3/update/firmware_file.h"
#include "ot3/update/progress.h"

namespace ot3::update {

/// What came from the browser.
struct Arrival {
    enum class Kind : std::uint8_t { Bytes, Silence, Closed };

    Kind kind = Kind::Silence;
    std::size_t bytes = 0;
};

/// The body of the request.
class Connection {
public:
    Connection() = default;
    Connection(const Connection&) = delete;
    Connection& operator=(const Connection&) = delete;
    Connection(Connection&&) = delete;
    Connection& operator=(Connection&&) = delete;

    /// Waits at most a second and puts what comes at the beginning of `room`.
    [[nodiscard]] virtual Arrival receive(std::span<std::uint8_t> room) = 0;

protected:
    ~Connection() = default;
};

/// Time, and the other tasks.
class Pace {
public:
    Pace() = default;
    Pace(const Pace&) = delete;
    Pace& operator=(const Pace&) = delete;
    Pace(Pace&&) = delete;
    Pace& operator=(Pace&&) = delete;

    [[nodiscard]] virtual std::uint32_t now_ms() = 0;
    /// Lets the other tasks run and shows the progress and that this one is not stuck: at least every few seconds.
    virtual void give_way() = 0;

protected:
    ~Pace() = default;
};

/// Takes a file into memory and checks it. Nothing else is changed by it (F08, section 4, points 2 to 5).
class Reception {
public:
    /// Longer than a gap in the Wi-Fi of some seconds: the computer sends again only after it has waited about as long
    /// once more.
    static constexpr std::uint32_t kSilenceMs = 15'000;
    static constexpr std::uint32_t kLongestMs = 300'000;

    enum class Result : std::uint8_t {
        Good,
        BadFile,  ///< see report()
        Timeout,
        Lost,  ///< the connection is gone
    };

    Reception(Pace& pace, Progress& progress) : pace_(pace), progress_(progress) {}
    ~Reception() = default;
    Reception(const Reception&) = delete;
    Reception& operator=(const Reception&) = delete;
    Reception(Reception&&) = delete;
    Reception& operator=(Reception&&) = delete;

    /// memory: at least file_bytes, or as long as the slot. A file that is too long is refused without reading it.
    [[nodiscard]] Result run(Connection& connection, std::span<std::uint8_t> memory, std::size_t file_bytes,
                             const Thermostat& thermostat);
    [[nodiscard]] const FileReport& report() const { return check_.has_value() ? check_->report() : report_; }

private:
    [[nodiscard]] Result take(Connection& connection, std::span<std::uint8_t> file);
    [[nodiscard]] Result take_part(Connection& connection, std::span<std::uint8_t> file, const Thermostat& thermostat);
    [[nodiscard]] Result check(std::span<const std::uint8_t> file, const Thermostat& thermostat);
    void pause();

    Pace& pace_;
    Progress& progress_;
    FileReport report_;               ///< of the first bytes
    std::optional<FileCheck> check_;  ///< of the whole file
    std::uint32_t begin_ms_ = 0;
    std::uint32_t last_byte_ms_ = 0;
    std::uint32_t last_pause_ms_ = 0;
    std::size_t taken_ = 0;
};

}  // namespace ot3::update
