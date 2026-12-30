#include "ot3/ot_capability.h"

#include <algorithm>
#include <span>

#include "ot3/ot_data_id.h"

namespace ot3::link {

namespace {

constexpr std::uint8_t kFailuresUntilUnsupported = 3;
constexpr unsigned kMemberIdShift = 8;  // identity = member ID x 256 + product type

}  // namespace

void CapabilityMap::learn(const Frame& answer) {
    const std::optional<std::size_t> index = index_of(answer.data_id);
    if (!index.has_value()) {
        return;
    }
    Entry& entry = std::span(entries_)[*index];
    if (is_acknowledge(answer.type)) {
        entry.failures = 0;
        if (entry.state == Capability::Probing) {
            entry.state = Capability::Supported;
        }
    } else if (answer.type == MessageType::UnknownDataId && entry.state != Capability::Unsupported) {
        ++entry.failures;
        if (entry.failures == kFailuresUntilUnsupported) {
            entry.state = Capability::Unsupported;
        }
    }
}

Capability CapabilityMap::state(std::uint8_t data_id) const {
    const std::optional<std::size_t> index = index_of(data_id);
    return index.has_value() ? std::span(entries_)[*index].state : Capability::Supported;
}

void CapabilityMap::quarantine(std::uint8_t data_id) {
    const std::optional<std::size_t> index = index_of(data_id);
    if (index.has_value() && state(data_id) == Capability::Supported && may_be_quarantined(data_id)) {
        std::span(entries_)[*index].state = Capability::Quarantined;
    }
}

void CapabilityMap::release(std::uint8_t data_id) {
    const std::optional<std::size_t> index = index_of(data_id);
    if (index.has_value() && state(data_id) == Capability::Quarantined) {
        std::span(entries_)[*index].state = Capability::Supported;
    }
}

bool CapabilityMap::load(const CapabilityRecord& record, std::uint16_t identity) {
    entries_ = {};
    // At start-up the member ID is still 0, so the stored states are taken as they are.
    const bool boiler_is_known = (identity >> kMemberIdShift) != 0;
    if (record.identity != 0 && boiler_is_known && record.identity != identity) {
        return false;
    }
    std::uint32_t bit = 1;
    for (std::size_t i = 0; i < kIds.size(); ++i) {
        Entry& entry = std::span(entries_)[i];
        if ((record.unsupported & bit) != 0) {
            entry.state = Capability::Unsupported;
        } else if ((record.quarantined & bit) != 0 && may_be_quarantined(std::span(kIds)[i])) {
            entry.state = Capability::Quarantined;
        }
        bit <<= 1U;
    }
    return true;
}

bool CapabilityMap::start_again_if_replaced(std::uint16_t stored_identity, std::uint16_t identity) {
    if (stored_identity == 0 || identity == 0 || stored_identity == identity) {
        return false;
    }
    entries_ = {};
    return true;
}

std::optional<std::size_t> CapabilityMap::index_of(std::uint8_t data_id) {
    const auto* const found = std::ranges::find(kIds, data_id);
    if (found == kIds.end()) {
        return std::nullopt;
    }
    return static_cast<std::size_t>(found - kIds.begin());
}

bool CapabilityMap::may_be_quarantined(std::uint8_t data_id) const {
    const bool is_judged_by_change = data_id == data_id::kOutsideTemperature || data_id == data_id::kBurnerStarts;
    return !(no_quarantine_for_steady_values_ && is_judged_by_change);
}

std::uint32_t CapabilityMap::mask_of(Capability wanted) const {
    std::uint32_t mask = 0;
    std::uint32_t bit = 1;
    for (const Entry& entry : entries_) {
        if (entry.state == wanted) {
            mask |= bit;
        }
        bit <<= 1U;
    }
    return mask;
}

}  // namespace ot3::link
