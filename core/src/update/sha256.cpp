#include "ot3/update/sha256.h"

#include <bit>

namespace ot3::update {

namespace {

constexpr std::size_t kRounds = 64;
constexpr unsigned kBitsPerByte = 8;
constexpr std::uint32_t kByteMask = 0xFF;

// FIPS 180-4, 4.2.2
constexpr std::array<std::uint32_t, kRounds> kRoundConstants = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2,
};

/// The bits by which the four mixing functions of 4.1.2 turn a word; the small ones shift by the last number.
struct Turns {
    int first;
    int second;
    int third;
};
constexpr Turns kBigSigma0 = {.first = 2, .second = 13, .third = 22};
constexpr Turns kBigSigma1 = {.first = 6, .second = 11, .third = 25};
constexpr Turns kSmallSigma0 = {.first = 7, .second = 18, .third = 3};
constexpr Turns kSmallSigma1 = {.first = 17, .second = 19, .third = 10};

constexpr std::uint32_t big_sigma(std::uint32_t x, const Turns& turns) {
    return std::rotr(x, turns.first) ^ std::rotr(x, turns.second) ^ std::rotr(x, turns.third);
}
constexpr std::uint32_t small_sigma(std::uint32_t x, const Turns& turns) {
    return std::rotr(x, turns.first) ^ std::rotr(x, turns.second) ^ (x >> static_cast<unsigned>(turns.third));
}
constexpr std::uint32_t choose(std::uint32_t x, std::uint32_t y, std::uint32_t z) {
    return (x & y) ^ (~x & z);
}
constexpr std::uint32_t majority(std::uint32_t x, std::uint32_t y, std::uint32_t z) {
    return (x & y) ^ (x & z) ^ (y & z);
}

constexpr std::size_t kBlockWords = 16;

/// The last 16 words of the message schedule (6.2.2, step 1); more are never needed.
using Schedule = std::array<std::uint32_t, kBlockWords>;

// Functions marked noinline keep their stack frames apart, so that they do not add up in one.

/// The first 16 words are the block, big-endian.
[[nodiscard, gnu::noinline]] std::uint32_t read_word(std::span<const std::uint8_t> block, std::size_t round) {
    std::uint32_t word = 0;
    for (std::size_t i = 0; i < sizeof(word); ++i) {
        word = (word << kBitsPerByte) | block[(round * sizeof(word)) + i];
    }
    return word;
}

/// Each further one comes from four before it. The place of the new one still holds the oldest of them.
[[gnu::noinline]] void replace_oldest(Schedule& words, std::size_t round) {
    constexpr std::size_t kBack2 = kBlockWords - 2;
    constexpr std::size_t kBack7 = kBlockWords - 7;
    constexpr std::size_t kBack15 = kBlockWords - 15;
    words.at(round % kBlockWords) += small_sigma(words.at((round + kBack2) % kBlockWords), kSmallSigma1) +
                                     words.at((round + kBack7) % kBlockWords) +
                                     small_sigma(words.at((round + kBack15) % kBlockWords), kSmallSigma0);
}

/// One of the 64 rounds; the working words, called a to h there, move on by one place (6.2.2, step 3).
[[gnu::noinline]] void do_round(std::span<std::uint32_t> work, std::uint32_t addition) {
    constexpr std::size_t kE = 4;
    constexpr std::size_t kH = 7;
    const std::uint32_t first =
        work[kH] + big_sigma(work[kE], kBigSigma1) + choose(work[kE], work[kE + 1], work[kE + 2]) + addition;
    const std::uint32_t second = big_sigma(work[0], kBigSigma0) + majority(work[0], work[1], work[2]);
    for (std::size_t i = kH; i > 0; --i) {
        work[i] = work[i - 1];
    }
    work[kE] += first;
    work[0] = first + second;
}

}  // namespace

void Sha256::take_block(std::span<const std::uint8_t, kBlockBytes> block) {
    Schedule words{};
    std::array<std::uint32_t, kStateWords> work = state_;
    for (std::size_t i = 0; i < kRounds; ++i) {
        if (i < kBlockWords) {
            words.at(i) = read_word(block, i);
        } else {
            replace_oldest(words, i);
        }
        do_round(work, kRoundConstants.at(i) + words.at(i % kBlockWords));
    }
    for (std::size_t i = 0; i < kStateWords; ++i) {
        state_.at(i) += work.at(i);
    }
}

void Sha256::add_byte(std::uint8_t byte) {
    waiting_.at(waiting_size_) = byte;
    ++waiting_size_;
    if (waiting_size_ == kBlockBytes) {
        take_block(waiting_);
        waiting_size_ = 0;
    }
}

void Sha256::add(std::span<const std::uint8_t> data) {
    total_bytes_ += data.size();
    while (!data.empty()) {
        if (waiting_size_ == 0 && data.size() >= kBlockBytes) {
            take_block(data.first<kBlockBytes>());
            data = data.subspan(kBlockBytes);
        } else {
            add_byte(data.front());
            data = data.subspan(1);
        }
    }
}

Digest Sha256::finish() {
    constexpr std::uint8_t kEndMark = 0x80;
    constexpr std::size_t kLengthAt = kBlockBytes - sizeof(std::uint64_t);
    const std::uint64_t total_bits = total_bytes_ * kBitsPerByte;
    add_byte(kEndMark);
    while (waiting_size_ != kLengthAt) {
        add_byte(0);
    }
    for (std::size_t i = sizeof(total_bits); i > 0; --i) {
        add_byte(static_cast<std::uint8_t>((total_bits >> ((i - 1) * kBitsPerByte)) & kByteMask));
    }
    Digest digest{};
    for (std::size_t i = 0; i < digest.size(); ++i) {
        const std::size_t shift = (sizeof(std::uint32_t) - 1 - (i % sizeof(std::uint32_t))) * kBitsPerByte;
        digest.at(i) = static_cast<std::uint8_t>((state_.at(i / sizeof(std::uint32_t)) >> shift) & kByteMask);
    }
    return digest;
}

}  // namespace ot3::update
