#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

#include "radio.h"

namespace ot3::network {

/// Longest question over UDP (RFC 1035, 2.3.4). The answer to it is a little longer.
inline constexpr std::size_t kLongestDnsQuestion = 512;
inline constexpr std::size_t kLongestDnsAnswer = kLongestDnsQuestion + 16;

/// The DNS server of the set-up portal: every name has the address of the unit, so that phones find the set-up page by
/// themselves. A question for another kind of record gets an empty answer. Returns the length of the answer; 0: this
/// is no question, or it does not fit.
[[nodiscard]] std::size_t answer_dns(std::span<const std::uint8_t> question, const Ipv4& address,
                                     std::span<std::uint8_t> answer);

}  // namespace ot3::network
