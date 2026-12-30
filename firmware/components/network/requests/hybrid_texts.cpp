#include "ot3/network/hybrid_texts.h"

#include <algorithm>
#include <array>
#include <cstdint>

#include "short_text.h"

namespace ot3::network {

namespace {

using HybridText = ShortText<kLongestHybridText>;

std::string_view text_of(hybrid::State state) {
    constexpr std::array<std::string_view, 8> kNames = {
        "idle", "demand", "burn-hold", "off-lock", "pwm-on", "pwm-off", "frost", "defrost",
    };
    return std::span(kNames)[static_cast<std::size_t>(state)];
}

std::string_view copy_to(std::span<char, kLongestHybridText> buffer, const HybridText& text) {
    std::ranges::copy(text.view(), buffer.begin());
    return {buffer.data(), text.view().size()};
}

}  // namespace

std::string_view hybrid_state_text(const hybrid::Result& result, std::span<char, kLongestHybridText> buffer) {
    const hybrid::Decision& decision = result.decision;
    HybridText text;
    text.add(result.on_fallback ? "fb-pi" : "ff+trim").add(result.window_open ? "+win" : "");
    text.add(" | ").add(text_of(decision.state));
    text.add(" | ff=").add(number_text(result.curve_c, Decimals::One).view());
    text.add(" trim=").add(number_text(result.trim_k, Decimals::Two).view());
    text.add(" tset=").add(number_text(hybrid::flow_setpoint(decision), Decimals::One).view());
    text.add(" dm=").add(number_text(decision.degree_minutes, Decimals::None).view());
    text.add(decision.heating_limited ? " HL" : "").add(decision.coasting ? " coast" : "");
    text.add(decision.condensing_guard ? " cond" : "").add(result.reach_assist ? " reach" : "");
    return copy_to(buffer, text);
}

std::string_view capability_text(const link::CapabilityMap* map, std::span<char, kLongestHybridText> buffer) {
    constexpr std::string_view kLetters = "PSUQ";  // in the order of link::Capability
    HybridText text;
    for (const std::uint8_t id : link::CapabilityMap::kIds) {
        const link::Capability state = map == nullptr ? link::Capability::Probing : map->state(id);
        const std::string_view letter = rest_after(kLetters, static_cast<std::size_t>(state));
        text.add(number_text(std::uint32_t{id}).view()).add(":").add(front_of(letter, 1)).add(" ");
    }
    return copy_to(buffer, text);
}

}  // namespace ot3::network
