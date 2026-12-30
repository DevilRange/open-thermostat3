// A thermostat for the tests of the update: two slots as they are after each kind of start, a browser and a clock.
#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "firmware_image.h"
#include "ot3/update/reception.h"
#include "ot3/update/slots.h"

namespace ot3::test {

/// What a program says about itself: version and build.
inline update::FileFacts program(std::string_view version, std::uint8_t build) {
    update::FileFacts facts;
    (void)facts.version.append(version);
    (void)facts.project.append("open_thermostat3");
    facts.build.fill(build);
    return facts;
}

/// The slots as a list of what was done to them.
class FakeSlots final : public update::Slots {
public:
    update::SlotState running = update::SlotState::Confirmed;
    update::SlotState other = update::SlotState::None;
    bool has_other = true;
    update::FileFacts other_facts = program("1.2.0", 2);
    int works = 1'000'000;  ///< so many of the calls that change something succeed
    std::vector<std::string> done;
    File written;

    [[nodiscard]] update::SlotState running_state() override { return running; }
    [[nodiscard]] update::SlotState other_state() override { return other; }
    [[nodiscard]] bool read_other(update::FileFacts& facts) override {
        facts = has_other ? other_facts : update::FileFacts{};
        return has_other;
    }
    [[nodiscard]] bool begin() override { return note("begin"); }
    [[nodiscard]] bool write(std::span<const std::uint8_t> part) override {
        written.insert(written.end(), part.begin(), part.end());
        return note("write");
    }
    [[nodiscard]] bool finish() override { return note("finish"); }
    [[nodiscard]] bool start_other() override { return note("start other"); }
    [[nodiscard]] bool confirm_running() override { return note("confirm"); }
    [[nodiscard]] bool leave_running() override { return note("leave"); }

private:
    bool note(std::string_view what) {
        done.emplace_back(what);
        --works;
        return works >= 0;
    }
};

class FakePace final : public update::Pace {
public:
    std::uint32_t now = 0xFFFFFF00;  // the counter wraps soon
    int pauses = 0;
    std::uint32_t longest_without_pause_ms = 0;  ///< the watchdog of the task ends 30 s of it

    [[nodiscard]] std::uint32_t now_ms() override { return now; }
    void give_way() override {
        ++pauses;
        longest_without_pause_ms = std::max(longest_without_pause_ms, now - last_pause_ms_);
        last_pause_ms_ = now;
    }

private:
    std::uint32_t last_pause_ms_ = now;
};

/// Sends a file in pieces.
class FakeBrowser final : public update::Connection {
public:
    FakeBrowser(FakePace& pace, File file) : pace_(pace), file_(std::move(file)) {}

    std::size_t piece = 1460;
    std::uint32_t ms_per_piece = 1;
    std::size_t silent_from = SIZE_MAX;  ///< from this byte on nothing comes any more
    std::size_t closed_at = SIZE_MAX;
    std::size_t sent = 0;

    [[nodiscard]] update::Arrival receive(std::span<std::uint8_t> room) override {
        constexpr std::uint32_t kLongestWait = 1000;
        if (sent >= closed_at) {
            return {.kind = update::Arrival::Kind::Closed};
        }
        if (sent >= silent_from || waited_ + kLongestWait < ms_per_piece) {
            waited_ += kLongestWait;
            pace_.now += kLongestWait;
            return {.kind = update::Arrival::Kind::Silence};
        }
        pace_.now += ms_per_piece - waited_;
        waited_ = 0;
        const std::size_t length =
            std::min({piece, room.size(), std::min({file_.size(), silent_from, closed_at}) - sent});
        std::copy_n(file_.begin() + static_cast<std::ptrdiff_t>(sent), length, room.begin());
        sent += length;
        return {.kind = update::Arrival::Kind::Bytes, .bytes = length};
    }

private:
    FakePace& pace_;
    File file_;
    std::uint32_t waited_ = 0;
};

}  // namespace ot3::test
