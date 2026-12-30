#pragma once

#include <cstdint>
#include <deque>
#include <map>
#include <optional>
#include <utility>

#include "ot3/ot_data_id.h"
#include "ot_fixture.h"

namespace ot3::test {

/// How the other end of the UART behaves.
enum class Peer : std::uint8_t {
    Answering,     ///< boiler and STM32 work
    BoilerSilent,  ///< the STM32 reports a timeout after 1000 ms
    Stm32Silent,
};

struct SimulationSetup {
    std::uint32_t first_pass_ms = 1000;  ///< clock at the first pass
    std::uint64_t answer_after_ms = 100;
    Peer peer = Peer::Answering;
    Deviations deviations = kOriginal;
};

/// The OpenTherm task, the STM32 and a boiler that acknowledges and keeps what is written, with a simulated clock. Room
/// 20, setpoint 21, flow setpoint 40 by hand, as in 02-polling.json and 02-wrap.json. All times count from the first
/// pass.
class Simulation {
public:
    explicit Simulation(const SimulationSetup& setup);

    /// Runs one pass or one answer, whichever comes next. Returns its time, or nothing if that would be at `end_ms` or
    /// later.
    std::optional<std::uint64_t> step(std::uint64_t end_ms);
    void run_until(std::uint64_t end_ms);

    /// Lets time pass in which the task does not run. At most 24 days, the reach of the timers.
    void skip(std::uint32_t duration_ms) { first_pass_ms_ += duration_ms; }

    void set_peer(Peer peer) { peer_ = peer; }
    /// For one ID only. Counts as long as the rest is answered.
    void set_peer_for(std::uint8_t data_id, Peer peer) { peer_for_[data_id] = peer; }
    void set_room(float room_c) { room_c_ = room_c; }
    /// What the boiler answers when an ID is read. Without it: 0.
    void set_value(std::uint8_t data_id, std::uint16_t data) { values_[data_id] = data; }
    /// An ID that the boiler does not acknowledge, but answers with UNKNOWN-DATAID or DATA-INVALID.
    void refuse(std::uint8_t data_id, link::MessageType type) { refused_[data_id] = type; }
    void accept(std::uint8_t data_id) { refused_.erase(data_id); }

    [[nodiscard]] Fixture& fixture() { return fixture_; }

    /// The word sent in the last step, if any.
    [[nodiscard]] std::optional<std::uint32_t> sent() const { return sent_; }
    /// The answer that arrived in the last step, if any.
    [[nodiscard]] std::optional<std::uint32_t> received() const { return received_; }
    /// The last value that the boiler took for each ID.
    [[nodiscard]] const std::map<std::uint8_t, std::uint16_t>& written() const { return written_; }

    /// Fault D1 (b): the original counts the log time up one by one, with interrupts masked, until it is later than the
    /// entry before. Our code gives the same time at once; a large jump tells that the original hangs here.
    [[nodiscard]] bool original_hangs() const { return original_hangs_; }

private:
    [[nodiscard]] link::OpenThermAnswer answer_to(std::uint32_t word);
    [[nodiscard]] Peer peer_for(std::uint32_t word) const;
    void pass(std::uint64_t time_ms);
    void receive();
    void check_log_time(std::uint32_t stamp_ms);

    Fixture fixture_;
    std::uint32_t first_pass_ms_;
    std::uint64_t answer_after_ms_;
    Peer peer_;
    std::map<std::uint8_t, Peer> peer_for_;
    float room_c_ = 20.0F;
    std::map<std::uint8_t, std::uint16_t> values_ = {
        {link::data_id::kBoilerConfiguration, 0x0100},  // hot water
        {link::data_id::kRemoteParameters, 0x0303},     // both setpoints can be written
        {link::data_id::kDhwBounds, 0x461E},            // 30 to 70, as long as nothing else is said
    };
    std::map<std::uint8_t, std::uint16_t> written_;
    std::map<std::uint8_t, link::MessageType> refused_;

    std::uint64_t next_pass_ms_ = 0;
    std::deque<std::pair<std::uint64_t, link::OpenThermAnswer>> pending_answers_;  ///< one for each word, in order
    std::optional<std::uint32_t> sent_;
    std::optional<std::uint32_t> received_;
    bool original_hangs_ = false;
};

}  // namespace ot3::test
