#include "sim/flash.h"

#include <algorithm>
#include <random>

namespace ot3::test {

void Flash::touch(std::size_t address) {
    touched_.insert(address / kSectorBytes);
}

Flash::Fate Flash::change(std::size_t address, std::span<const std::uint8_t> now) {
    const std::size_t number = changes_;
    ++changes_;
    if (broken_from_.has_value() && number >= *broken_from_) {
        return Fate::Refused;
    }
    touch(address);
    const auto target = std::span(bytes_).subspan(address, now.size());
    if (number != cut_at_) {
        std::ranges::copy(now, target.begin());
        return Fate::Done;
    }
    if (remains_ == Remains::Half) {
        std::ranges::copy(now.first(now.size() / 2), target.begin());
    } else if (remains_ == Remains::Garbage) {
        std::mt19937 random(static_cast<unsigned>(number));
        std::ranges::generate(target, [&random] { return static_cast<std::uint8_t>(random()); });
    }
    cut_at_.reset();
    throw PowerCut{};
}

bool Flash::erase(std::size_t address, std::size_t length) {
    static const std::vector<std::uint8_t> kErased(kSectorBytes, 0xFF);
    if (address % kSectorBytes != 0 || length % kSectorBytes != 0) {
        return false;
    }
    for (std::size_t at = address; at < address + length; at += kSectorBytes) {
        if (change(at, kErased) == Fate::Refused) {
            return false;
        }
    }
    return true;
}

bool Flash::write(std::size_t address, std::span<const std::uint8_t> data) {
    while (!data.empty()) {
        const std::size_t length = std::min(kPageBytes - address % kPageBytes, data.size());
        std::vector<std::uint8_t> result(data.begin(), data.begin() + static_cast<std::ptrdiff_t>(length));
        for (std::size_t i = 0; i < length; ++i) {
            result[i] &= bytes_[address + i];  // writing only clears bits
        }
        if (change(address, result) == Fate::Refused) {
            return false;
        }
        address += length;
        data = data.subspan(length);
    }
    return true;
}

bool Flash::change_atomically(const std::function<void()>& apply) {
    const std::size_t number = changes_;
    ++changes_;
    if (broken_from_.has_value() && number >= *broken_from_) {
        return false;
    }
    if (number != cut_at_) {
        apply();
        return true;
    }
    cut_at_.reset();
    if (remains_ == Remains::Garbage) {
        apply();  // the last bit was already written
    }
    throw PowerCut{};
}

void Flash::place(std::size_t address, std::span<const std::uint8_t> data) {
    for (std::size_t at = address; at < address + data.size(); at += kSectorBytes) {
        touch(at);
    }
    touch(address + data.size() - 1);
    std::ranges::copy(data, bytes_.begin() + static_cast<std::ptrdiff_t>(address));
}

void Flash::cut_power_at(std::size_t change, Remains remains) {
    cut_at_ = changes_ + change;
    remains_ = remains;
}

void Flash::break_at(std::size_t change) {
    broken_from_ = changes_ + change;
}

void Flash::repair() {
    broken_from_.reset();
    cut_at_.reset();
}

void Flash::remember() {
    for (const std::size_t sector : touched_) {
        const auto from = static_cast<std::ptrdiff_t>(sector * kSectorBytes);
        std::copy_n(bytes_.begin() + from, kSectorBytes, remembered_.begin() + from);
    }
    touched_.clear();
}

void Flash::rewind() {
    for (const std::size_t sector : touched_) {
        const auto from = static_cast<std::ptrdiff_t>(sector * kSectorBytes);
        std::copy_n(remembered_.begin() + from, kSectorBytes, bytes_.begin() + from);
    }
    touched_.clear();
    changes_ = 0;
    repair();
}

}  // namespace ot3::test
