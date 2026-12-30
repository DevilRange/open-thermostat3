#include "sim/stm_boot_loader.h"

#include <algorithm>
#include <functional>
#include <numeric>

namespace ot3::sim {
namespace {

using Bytes = std::vector<std::uint8_t>;

constexpr std::uint8_t kAcknowledge = 0x79;
constexpr std::uint8_t kRefuse = 0x1F;
constexpr std::size_t kPageBytes = 128;
constexpr double kEraseMs = 22.0;  // the assumption of specs/05e, section 6

bool checksum_fits(const Bytes& bytes) {
    return std::accumulate(bytes.begin(), bytes.end(), 0, std::bit_xor<>{}) == 0;
}

StmBootLoader::Answer refuse() {
    return {.bytes = {kRefuse}};
}

}  // namespace

StmBootLoader::Answer StmBootLoader::receive(std::span<const std::uint8_t> bytes) {
    received_.insert(received_.end(), bytes.begin(), bytes.end());
    const auto complete = [this](std::size_t size) { return received_.size() >= size; };
    Answer answer;
    switch (expects_) {
        case Expects::Synchronisation:
            answer = received_.front() == 0x7F ? Answer{.bytes = {kAcknowledge}} : refuse();
            expects_ = Expects::Command;
            break;
        case Expects::Command:
            if (!complete(2)) {
                return {};
            }
            answer = (received_[0] ^ received_[1]) == 0xFF ? command(received_[0]) : refuse();
            break;
        case Expects::ErasePage:
            if (!complete(short_erase_ ? 3 : 5)) {
                return {};
            }
            answer = erase_page();
            break;
        case Expects::WriteAddress:
        case Expects::ReadAddress:
            if (!complete(5)) {
                return {};
            }
            answer = address_for(expects_ == Expects::WriteAddress ? Expects::WriteContent : Expects::ReadCount);
            break;
        case Expects::WriteContent:
            if (!complete(received_[0] + 3U)) {
                return {};
            }
            answer = write_content();
            break;
        case Expects::ReadCount:
            if (!complete(2)) {
                return {};
            }
            answer = read_content();
            break;
    }
    received_.clear();
    return answer;
}

StmBootLoader::Answer StmBootLoader::command(std::uint8_t code) {
    if (refuses_) {
        return refuse();
    }
    if (code == erase_command()) {
        expects_ = Expects::ErasePage;
        return {.bytes = {kAcknowledge}};
    }
    switch (code) {
        case 0x00:
            return {.bytes = {kAcknowledge, 0x0B, 0x31, 0x00, 0x01, 0x02, 0x11, 0x21, 0x31, erase_command(), 0x63, 0x73,
                              0x82, 0x92, kAcknowledge}};
        case 0x01:
            return {.bytes = {kAcknowledge, 0x31, 0x00, 0x00, kAcknowledge}};
        case 0x02:
            return {.bytes = {kAcknowledge, 0x01, 0x04, 0x40, kAcknowledge}};
        case 0x11:
            expects_ = Expects::ReadAddress;
            return {.bytes = {kAcknowledge}};
        case 0x31:
            expects_ = Expects::WriteAddress;
            return {.bytes = {kAcknowledge}};
        default:
            return refuse();
    }
}

StmBootLoader::Answer StmBootLoader::erase_page() {
    expects_ = Expects::Command;
    const std::size_t page = short_erase_ ? received_[1] : (received_[2] * 256U) + received_[3];
    const std::size_t start = page * kPageBytes;
    if (!checksum_fits(received_) || start + kPageBytes > flash_.size()) {
        return refuse();
    }
    std::fill_n(flash_.begin() + static_cast<std::ptrdiff_t>(start), kPageBytes, std::uint8_t{0xFF});
    return {.after_ms = kEraseMs, .bytes = {kAcknowledge}};
}

StmBootLoader::Answer StmBootLoader::address_for(Expects next) {
    const bool in_flash = received_[0] == 0x08 && received_[1] == 0x00;
    address_ = (received_[2] * 256U) + received_[3];
    const bool possible = checksum_fits(received_) && in_flash;
    expects_ = possible ? next : Expects::Command;
    return possible ? Answer{.bytes = {kAcknowledge}} : refuse();
}

StmBootLoader::Answer StmBootLoader::write_content() {
    expects_ = Expects::Command;
    const Bytes content(received_.begin() + 1, received_.end() - 1);
    const auto target = flash_.begin() + static_cast<std::ptrdiff_t>(address_);
    const bool erased = std::all_of(target, target + static_cast<std::ptrdiff_t>(content.size()),
                                    [](std::uint8_t cell) { return cell == 0xFF; });
    if (!checksum_fits(received_) || !erased) {
        return refuse();
    }
    std::ranges::copy(content, target);
    if (worn_cell_.has_value()) {
        flash_[*worn_cell_] = 0xFF;
    }
    return {.after_ms = 10.0, .bytes = {kAcknowledge}};
}

StmBootLoader::Answer StmBootLoader::read_content() {
    expects_ = Expects::Command;
    Bytes answer{kAcknowledge};
    const auto start = flash_.begin() + static_cast<std::ptrdiff_t>(address_);
    answer.insert(answer.end(), start, start + received_[0] + 1);
    return {.bytes = answer};
}

}  // namespace ot3::sim
