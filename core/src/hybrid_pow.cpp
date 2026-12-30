// Derived from FreeBSD lib/msun/src/e_powf.c, reduced to the range of the flow curve, with the mask of spec 04, 2.1.
// Its notice:
//
// e_powf.c -- float version of e_pow.c.
// Conversion to float by Ian Lance Taylor, Cygnus Support, ian@cygnus.com.
// ====================================================
// Copyright (C) 1993 by Sun Microsystems, Inc. All rights reserved.
//
// Developed at SunPro, a Sun Microsystems, Inc. business.
// Permission to use, copy, modify, and distribute this
// software is freely granted, provided that this notice
// is preserved.
// ====================================================

#include "ot3/hybrid_pow.h"

#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <numeric>

namespace ot3::hybrid {
namespace {

/// A number as the sum of a part with few digits, whose products are exact, and a small rest.
struct Split {
    float high;
    float low;
};

/// The logarithm is taken relative to 1 or 1.5, whichever is closer.
struct Reference {
    float value;
    float log2_high;
    float log2_low;
    std::uint32_t half_bits;  ///< (value - 1) / 2 as it is added to the bits of a number from 2 to 4
};

constexpr Reference kOne{1.0F, 0.0F, 0.0F, 0};
constexpr Reference kOneAndHalf{1.5F, 5.84960938e-01F, 1.56322085e-06F, 0x00200000U};

constexpr std::uint32_t kUpperBits = 0xFFFFF000U;
constexpr std::uint32_t kFractionBits = 0x007FFFFFU;
constexpr std::uint32_t kBitsOfOne = 0x3F800000U;
constexpr std::uint32_t kSmallestNormal = 0x00800000U;
constexpr int kFractionLength = 23;
constexpr int kExponentBias = 127;

float upper_part(float value) {
    return std::bit_cast<float>(std::bit_cast<std::uint32_t>(value) & kUpperBits);
}

/// Evaluates a polynomial from the inside out. The factor of the highest power comes first.
template <std::size_t kCount>
float polynomial(float x, const std::array<float, kCount>& factors) {
    return std::accumulate(factors.begin(), factors.end(), 0.0F,
                           [x](float sum, float factor) { return factor + (x * sum); });
}

/// log2 of `mantissa`, which lies around 1, plus `exponent`.
Split log2_near_one(float mantissa, const Reference& reference, float exponent) {
    constexpr std::array kSeries{
        2.0697501302e-01F, 2.3066075146e-01F, 2.7272811532e-01F,
        3.3333334327e-01F, 4.2857143283e-01F, 6.0000002384e-01F,
    };
    constexpr float kFactor = 9.6179670095e-01F;  // 2 / (3 ln 2)
    constexpr float kFactorHigh = 9.6191406250e-01F;
    constexpr float kFactorLow = -1.1736857402e-04F;
    constexpr std::uint32_t kHalfOfTwoToFour = 0x20000000U;
    constexpr std::uint32_t kHalfUnit = 0x00400000U;
    constexpr float kThree = 3.0F;

    // s = (m - r) / (m + r), split
    const float difference = mantissa - reference.value;
    const float reciprocal = 1.0F / (mantissa + reference.value);
    const float s = difference * reciprocal;
    const float s_high = upper_part(s);
    const std::uint32_t half_mantissa =
        ((std::bit_cast<std::uint32_t>(mantissa) >> 1U) & kUpperBits) | kHalfOfTwoToFour;
    const float sum_high = std::bit_cast<float>(half_mantissa + kHalfUnit + reference.half_bits);
    const float sum_low = mantissa - (sum_high - reference.value);
    const float s_low = reciprocal * ((difference - (s_high * sum_high)) - (s_high * sum_low));

    // the series of the logarithm
    const float s2 = s * s;
    float rest = s2 * s2 * polynomial(s2, kSeries);
    rest += s_low * (s_high + s);
    const float s_high2 = s_high * s_high;
    const float series_high = upper_part(kThree + s_high2 + rest);
    const float series_low = rest - ((series_high - kThree) - s_high2);
    const float product = s_high * series_high;
    const float product_rest = (s_low * series_high) + (series_low * s);
    const float log_high = upper_part(product + product_rest);
    const float log_low = product_rest - (log_high - product);

    const float z_high = kFactorHigh * log_high;
    const float z_low = (kFactorLow * log_high) + (log_low * kFactor) + reference.log2_low;
    const float high = upper_part(((z_high + z_low) + reference.log2_high) + exponent);
    return {high, z_low - (((high - exponent) - reference.log2_high) - z_high)};
}

/// log2 of a positive number.
Split log2_split(float value) {
    constexpr float kTwoTo24 = 16777216.0F;
    constexpr int kSubnormalShift = 24;
    constexpr std::uint32_t kRootOfThreeHalves = 0x001CC471U;  // fraction bits of sqrt(1.5) and sqrt(3)
    constexpr std::uint32_t kRootOfThree = 0x005DB3D7U;

    int exponent = -kExponentBias;
    std::uint32_t bits = std::bit_cast<std::uint32_t>(value);
    if (bits < kSmallestNormal) {
        bits = std::bit_cast<std::uint32_t>(value * kTwoTo24);
        exponent -= kSubnormalShift;
    }
    exponent += static_cast<int>(bits >> static_cast<unsigned>(kFractionLength));
    const std::uint32_t fraction = bits & kFractionBits;
    const std::uint32_t mantissa = fraction | kBitsOfOne;
    if (fraction <= kRootOfThreeHalves) {
        return log2_near_one(std::bit_cast<float>(mantissa), kOne, static_cast<float>(exponent));
    }
    if (fraction < kRootOfThree) {
        return log2_near_one(std::bit_cast<float>(mantissa), kOneAndHalf, static_cast<float>(exponent));
    }
    return log2_near_one(std::bit_cast<float>(mantissa - kSmallestNormal), kOne, static_cast<float>(exponent + 1));
}

/// 2 to the power of high + low, for sums below 128.
float exp2_split(Split power) {
    constexpr float kLn2 = 6.9314718246e-01F;
    constexpr float kLn2High = 6.93145752e-01F;
    constexpr float kLn2Low = 1.42860654e-06F;
    constexpr std::array kSeries{
        4.1381369442e-08F, -1.6533901999e-06F, 6.6137559770e-05F, -2.7777778450e-03F, 1.6666667163e-01F,
    };
    constexpr float kTwo = 2.0F;
    constexpr float kHalf = 0.5F;
    constexpr float kUnderflow = -150.0F;

    const float sum = power.low + power.high;
    if (sum < kUnderflow || (sum == kUnderflow && power.low <= sum - power.high)) {
        return 0.0F;
    }
    float whole = 0.0F;
    if (std::fabs(sum) > kHalf) {
        whole = std::round(sum);
        power.high -= whole;
    }
    const float t = upper_part(power.low + power.high);
    const float u = t * kLn2High;
    const float v = ((power.low - (t - power.high)) * kLn2) + (t * kLn2Low);
    const float z = u + v;
    const float w = v - (z - u);
    const float z2 = z * z;
    const float series = z - (z2 * polynomial(z2, kSeries));
    const float rest = ((z * series) / (series - kTwo)) - (w + (z * w));
    return std::scalbn(1.0F - (rest - z), static_cast<int>(whole));
}

}  // namespace

float curve_power(float base, float exponent) {
    constexpr float kSquareRoot = 0.5F;
    if (exponent == 0.0F) {
        return 1.0F;
    }
    if (exponent == 1.0F || base == 0.0F || base == 1.0F || std::isnan(base)) {
        return base;
    }
    if (exponent == kSquareRoot) {
        return std::sqrt(base);
    }
    const Split logarithm = log2_split(base);
    const float exponent_high = upper_part(exponent);
    const float low = ((exponent - exponent_high) * logarithm.high) + (exponent * logarithm.low);
    return exp2_split({exponent_high * logarithm.high, low});
}

}  // namespace ot3::hybrid
