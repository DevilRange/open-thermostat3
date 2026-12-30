#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "ot_word.h"
#include "simulation.h"
#include "thermostat_port.h"
#include "uart_frame.h"

namespace ot3::sim {

/// What a planted fault may look at.
struct Moment {
    const StepInput& input;
    const ThermostatState& right;  ///< what the thermostat really wants
    std::int64_t running_ms = 0;   ///< since the last start
    std::int64_t total_ms = 0;     ///< running time of all starts together
};

/// A fault planted behind a good thermostat: it changes the state, the words, or both. The words of IDs 0 and 1 follow
/// a changed state.
struct Tampering {
    std::string name;
    std::function<void(const Moment&, ThermostatState&)> state;
    std::function<void(const Moment&, Word&)> word;
};

class TamperedThermostat final : public Thermostat {
public:
    TamperedThermostat(std::unique_ptr<Thermostat> good, Tampering fault)
        : good_(std::move(good)), fault_(std::move(fault)) {}

    void start(StartReason reason, const StepInput& first) override;
    void step(const StepInput& input, std::vector<std::uint8_t>& to_stm32) override;
    [[nodiscard]] ThermostatState state() const override { return state_; }

private:
    void change(const Moment& moment, Word& word) const;

    std::unique_ptr<Thermostat> good_;
    Tampering fault_;
    ThermostatState state_;
    FrameReader reader_;
    std::uint32_t last_ms_ = 0;
    std::int64_t running_ms_ = 0;
    std::int64_t total_ms_ = 0;
};

[[nodiscard]] MakeThermostat tampered(const MakeThermostat& good, const Tampering& fault);

}  // namespace ot3::sim
