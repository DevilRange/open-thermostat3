#include "ot3/update/update_record.h"

#include <array>
#include <span>

namespace ot3::update {

namespace {

constexpr std::string_view kKey = "last";
constexpr std::string_view kTestKey = "test";
constexpr std::string_view kOldBootloaderKey = "old-loader";
constexpr std::string_view kVisitKey = "visit";

// Layout 1. A later version may add to the end; it must not change what is here.
constexpr std::byte kLayout{1};
constexpr std::size_t kTextBytes = FileFacts::kTextBytes;
constexpr std::size_t kFromAt = 1;
constexpr std::size_t kToAt = kFromAt + kTextBytes;
constexpr std::size_t kBuildAt = kToAt + kTextBytes;
constexpr std::size_t kHadStm32At = kBuildAt + kDigestBytes;
constexpr std::size_t kOutcomeAt = kHadStm32At + 1;
constexpr std::size_t kReasonAt = kOutcomeAt + 1;
constexpr std::size_t kSeenAt = kReasonAt + 1;
constexpr std::size_t kStartsAt = kSeenAt + 1;
constexpr std::size_t kPartnersAt = kStartsAt + 1;  // missing in records of the first version
constexpr std::size_t kFewestBytes = kPartnersAt;
constexpr std::size_t kBytes = kPartnersAt + 1;
constexpr std::size_t kMostBytes = 160;  ///< room for what later versions add

// The bits at kPartnersAt
constexpr std::byte kHadBoiler{1};
constexpr std::byte kHadRoom{2};
constexpr std::byte kLostBoiler{4};
constexpr std::byte kLostRoom{8};

constexpr UpdateRecord kNone;

using Bytes = std::array<std::byte, kMostBytes>;

// Functions marked noinline keep their stack frames apart, so that they do not add up in one.

[[gnu::noinline]] void put_text(Bytes& bytes, std::size_t at, std::string_view text) {
    for (const char character : text) {
        bytes.at(at) = static_cast<std::byte>(character);
        ++at;
    }
}

/// False if there is something else than printable ASCII up to the first zero.
[[nodiscard, gnu::noinline]] bool take_text(UpdateRecord::Text& text, const Bytes& bytes, std::size_t at) {
    for (std::size_t i = at; i < at + kTextBytes && bytes.at(i) != std::byte{0}; ++i) {
        const char character = static_cast<char>(bytes.at(i));
        if (character < ' ' || character > '~') {
            return false;
        }
        (void)text.append({&character, 1});  // there is room: the field is as long as the text can be
    }
    return true;
}

void take_partners(UpdateRecord& record, std::byte bits) {
    const auto is_set = [bits](std::byte bit) { return (bits & bit) != std::byte{0}; };
    record.before.partners = {.boiler = is_set(kHadBoiler), .room = is_set(kHadRoom)};
    record.lost = {.boiler = is_set(kLostBoiler), .room = is_set(kLostRoom)};
}

[[nodiscard]] std::byte partners_of(const UpdateRecord& record) {
    const auto bit_if = [](bool is_set, std::byte bit) { return is_set ? bit : std::byte{0}; };
    return bit_if(record.before.partners.boiler, kHadBoiler) | bit_if(record.before.partners.room, kHadRoom) |
           bit_if(record.lost.boiler, kLostBoiler) | bit_if(record.lost.room, kLostRoom);
}

[[nodiscard, gnu::noinline]] bool take(UpdateRecord& record, const Bytes& bytes) {
    if (bytes[0] != kLayout || bytes[kOutcomeAt] > static_cast<std::byte>(Outcome::Kept) ||
        bytes[kReasonAt] > static_cast<std::byte>(ReturnReason::User)) {
        return false;
    }
    for (std::size_t i = 0; i < kDigestBytes; ++i) {
        record.build.at(i) = std::to_integer<std::uint8_t>(bytes.at(kBuildAt + i));
    }
    record.before.stm32 = bytes[kHadStm32At] != std::byte{0};
    record.outcome = static_cast<Outcome>(bytes[kOutcomeAt]);
    record.reason = static_cast<ReturnReason>(bytes[kReasonAt]);
    record.is_seen = bytes[kSeenAt] != std::byte{0};
    record.starts = std::to_integer<std::uint8_t>(bytes[kStartsAt]);
    take_partners(record, bytes[kPartnersAt]);
    return take_text(record.from, bytes, kFromAt) && take_text(record.to, bytes, kToAt);
}

[[gnu::noinline]] void put(Bytes& bytes, const UpdateRecord& record) {
    bytes[0] = kLayout;
    put_text(bytes, kFromAt, record.from.view());
    put_text(bytes, kToAt, record.to.view());
    for (std::size_t i = 0; i < kDigestBytes; ++i) {
        bytes.at(kBuildAt + i) = std::byte{record.build.at(i)};
    }
    bytes[kHadStm32At] = std::byte{record.before.stm32};
    bytes[kOutcomeAt] = static_cast<std::byte>(record.outcome);
    bytes[kReasonAt] = static_cast<std::byte>(record.reason);
    bytes[kSeenAt] = std::byte{record.is_seen};
    bytes[kStartsAt] = std::byte{record.starts};
    bytes[kPartnersAt] = partners_of(record);
}

}  // namespace

bool RecordStore::load(UpdateRecord& record) {
    Bytes bytes{};
    record = kNone;
    if (storage_.read(kKey, StoredType::Blob, bytes).value_or(0) < kFewestBytes) {
        return false;
    }
    if (!take(record, bytes)) {
        record = kNone;
        return false;
    }
    return true;
}

bool RecordStore::save(const UpdateRecord& record) {
    Bytes bytes{};
    put(bytes, record);
    return storage_.write(kKey, StoredType::Blob, std::span(bytes).first<kBytes>());
}

void RecordStore::erase() {
    storage_.erase(kKey);
}

Bootloader RecordStore::bootloader() {
    const auto value = read_number<std::uint8_t>(storage_, kOldBootloaderKey);
    if (!value.has_value()) {
        return Bootloader::Unknown;
    }
    return *value == 0 ? Bootloader::KnowsTrials : Bootloader::Old;
}

void RecordStore::note_bootloader(Bootloader now) {
    if (now != bootloader()) {
        (void)write_number(storage_, kOldBootloaderKey, static_cast<std::uint8_t>(now == Bootloader::Old ? 1 : 0));
    }
}

Visit RecordStore::visit() {
    const std::uint8_t value = read_number<std::uint8_t>(storage_, kVisitKey).value_or(0);
    return value <= static_cast<std::uint8_t>(Visit::Back) ? static_cast<Visit>(value) : Visit::None;
}

void RecordStore::note_visit(Visit now) {
    if (now != visit()) {
        (void)write_number(storage_, kVisitKey, static_cast<std::uint8_t>(now));
    }
}

bool RecordStore::works() {
    const std::uint32_t value = read_number<std::uint32_t>(storage_, kTestKey).value_or(0) + 1;
    return write_number(storage_, kTestKey, value) && read_number<std::uint32_t>(storage_, kTestKey) == value;
}

}  // namespace ot3::update
