#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "ot3/ot_frame.h"

namespace ot3::link {

enum class Capability : std::uint8_t { Probing, Supported, Unsupported, Quarantined };

/// What is kept over a restart: bit n stands for the n-th ID of CapabilityMap::kIds.
struct CapabilityRecord {
    std::uint32_t unsupported = 0;
    std::uint32_t quarantined = 0;
    std::uint16_t identity = 0;         ///< see boiler_identity()
    bool outside_was_not_zero = false;  ///< see BoilerModel; our own addition, `capOutSeen` in the spec
    std::uint8_t ch_limit_c = 0;        ///< ChLimitWriter::limit_to_undo_c(); our own addition, `capChLimit`

    friend bool operator==(const CapabilityRecord&, const CapabilityRecord&) = default;
};

/// Learns which data IDs the boiler knows (spec 02, 4.7). IDs outside the list always count as supported.
class CapabilityMap {
public:
    static constexpr std::array<std::uint8_t, 18> kIds = {
        28, 27, 15, 17, 18, 33, 26, 32, 116, 120, 14, 56, 57, 127, 125, 9, 100, 7,
    };

    explicit CapabilityMap(bool no_quarantine_for_steady_values)
        : no_quarantine_for_steady_values_(no_quarantine_for_steady_values) {}

    /// Takes an accepted answer into account.
    void learn(const Frame& answer);

    [[nodiscard]] Capability state(std::uint8_t data_id) const;
    [[nodiscard]] bool is_unsupported(std::uint8_t data_id) const { return state(data_id) == Capability::Unsupported; }

    /// The value is not believable: Supported becomes Quarantined, other states stay.
    void quarantine(std::uint8_t data_id);

    /// The value is believable again: Quarantined becomes Supported, other states stay.
    void release(std::uint8_t data_id);

    /// At start-up. Returns false and stays empty if the record is of another boiler; at start-up the identity is still
    /// 0, so that is no obstacle.
    [[nodiscard]] bool load(const CapabilityRecord& record, std::uint16_t identity);

    /// Empties the map and returns true if both identities are known and differ.
    [[nodiscard]] bool start_again_if_replaced(std::uint16_t stored_identity, std::uint16_t identity);

    [[nodiscard]] std::uint32_t mask_of(Capability wanted) const;

private:
    struct Entry {
        Capability state = Capability::Probing;
        std::uint8_t failures = 0;
    };

    [[nodiscard]] static std::optional<std::size_t> index_of(std::uint8_t data_id);
    [[nodiscard]] bool may_be_quarantined(std::uint8_t data_id) const;
    std::array<Entry, kIds.size()> entries_{};
    bool no_quarantine_for_steady_values_;
};

}  // namespace ot3::link
