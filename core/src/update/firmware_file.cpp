#include "ot3/update/firmware_file.h"

#include <algorithm>
#include <numeric>
#include <string_view>

namespace ot3::update {

namespace {

using Bytes = std::span<const std::uint8_t>;

// Header of an image for the ESP32 (ESP-IDF, esp_app_format.h): places in the file.
constexpr std::uint8_t kImageMark = 0xE9;
constexpr std::size_t kSegmentCountAt = 1;
constexpr std::size_t kChipAt = 12;
constexpr std::size_t kOldestChipAt = 15;
constexpr std::size_t kNewestChipAt = 17;
constexpr std::size_t kHasDigestAt = 23;
constexpr std::size_t kHeaderBytes = 24;
constexpr std::uint16_t kEsp32S3 = 9;

/// A place in the file.
struct Field {
    std::size_t at;
    std::size_t bytes;
};

// Description of the program at the beginning of the first segment (esp_app_desc.h): places in the file.
constexpr std::size_t kDescriptionAt = 32;
constexpr std::size_t kDescriptionBytes = 256;
constexpr std::uint32_t kDescriptionMark = 0xABCD5432;
constexpr Field kVersion = {.at = kDescriptionAt + 16, .bytes = 32};
constexpr Field kProject = {.at = kDescriptionAt + 48, .bytes = 32};
constexpr Field kTime = {.at = kDescriptionAt + 80, .bytes = 16};
constexpr Field kDate = {.at = kDescriptionAt + 96, .bytes = 16};
constexpr std::size_t kBuildAt = kDescriptionAt + 144;
constexpr std::size_t kOldestBlockAt = kDescriptionAt + 176;
constexpr std::size_t kNewestBlockAt = kDescriptionAt + 178;

constexpr std::string_view kVendorsProject = "ot-thermostat-ard-idf";

// The list of partitions, which only a full image for the USB cable has.
constexpr std::size_t kPartitionsAt = 0x8000;
constexpr std::array<std::uint8_t, 2> kPartitionsMark = {0xAA, 0x50};

constexpr std::array<std::uint8_t, 2> kGzipMark = {0x1F, 0x8B};
constexpr std::array<std::uint8_t, 2> kZipMark = {0x50, 0x4B};

struct Range {
    std::uint32_t from;
    std::uint32_t to;  ///< the first address behind it
};

[[nodiscard]] constexpr bool contains(const Range& range, std::uint32_t address) {
    return address >= range.from && address < range.to;
}

// An image for the STM32 begins with the end of its stack and the address of its first instruction.
constexpr Range kStmMemory = {.from = 0x20000000, .to = 0x20040000};
constexpr Range kStmFlash = {.from = 0x08000000, .to = 0x08020000};
constexpr std::size_t kStmHeadBytes = 8;

[[nodiscard]] std::uint32_t number_at(Bytes bytes, std::size_t at, std::size_t width) {
    constexpr unsigned kBitsPerByte = 8;
    std::uint32_t number = 0;
    for (std::size_t i = width; i > 0; --i) {
        number = (number << kBitsPerByte) | bytes[at + i - 1];
    }
    return number;
}

[[nodiscard]] std::uint32_t word_at(Bytes bytes, std::size_t at) {
    return number_at(bytes, at, sizeof(std::uint32_t));
}

[[nodiscard]] std::uint16_t half_word_at(Bytes bytes, std::size_t at) {
    return static_cast<std::uint16_t>(number_at(bytes, at, sizeof(std::uint16_t)));
}

[[nodiscard]] bool has_at(Bytes bytes, std::size_t at, Bytes mark) {
    if (bytes.size() < at + mark.size()) {
        return false;
    }
    for (std::size_t i = 0; i < mark.size(); ++i) {
        if (bytes[at + i] != mark[i]) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] bool is_for_stm32(Bytes bytes) {
    if (bytes.size() < kStmHeadBytes) {
        return false;
    }
    const std::uint32_t first_instruction = word_at(bytes, sizeof(std::uint32_t));
    return contains(kStmMemory, word_at(bytes, 0)) && contains(kStmFlash, first_instruction) &&
           first_instruction % 2 == 1;
}

[[nodiscard]] bool is_image(Bytes bytes) {
    return !bytes.empty() && bytes.front() == kImageMark;
}

[[nodiscard]] bool is_described(Bytes bytes) {
    return bytes.size() >= kDescriptionAt + kDescriptionBytes && word_at(bytes, kDescriptionAt) == kDescriptionMark;
}

// Functions marked noinline keep their stack frames apart, so that they do not add up in one.

/// Adds a text of the description, up to the first zero.
template <std::size_t Capacity>
[[gnu::noinline]] void add_field(FixedText<Capacity>& text, Bytes file, Field field) {
    constexpr std::uint8_t kFirstPrintable = 0x20;
    constexpr std::uint8_t kLastPrintable = 0x7E;
    for (std::size_t at = field.at; at < field.at + field.bytes && file[at] != 0; ++at) {
        const std::uint8_t byte = file[at];
        const char character = byte >= kFirstPrintable && byte <= kLastPrintable ? static_cast<char>(byte) : '?';
        (void)text.append({&character, 1});  // there is room: no text is shorter than its fields
    }
}

/// 1 to 12 for a date that begins as compilers write it, or 0.
[[nodiscard, gnu::noinline]] std::size_t month_of(std::string_view date) {
    constexpr std::string_view kMonths = "JanFebMarAprMayJunJulAugSepOctNovDec";
    constexpr std::size_t kMonthLetters = 3;
    constexpr std::size_t kDateLetters = 11;
    if (date.size() != kDateLetters) {
        return 0;
    }
    const std::size_t at = kMonths.find(date.substr(0, kMonthLetters));
    return at < kMonths.size() && at % kMonthLetters == 0 ? (at / kMonthLetters) + 1 : 0;
}

/// "Dec  9 2026" becomes "2026-12-09".
[[gnu::noinline]] void add_day(FixedText<FileFacts::kBuiltBytes>& text, std::string_view date, std::size_t month) {
    constexpr std::size_t kDayAt = 4;
    constexpr std::size_t kYearAt = 7;
    constexpr std::size_t kTen = 10;
    const std::array<char, 6> month_and_day = {
        '-', static_cast<char>('0' + (month / kTen)),  static_cast<char>('0' + (month % kTen)),
        '-', date[kDayAt] == ' ' ? '0' : date[kDayAt], date[kDayAt + 1],
    };
    (void)text.append(date.substr(kYearAt));
    (void)text.append({month_and_day.data(), month_and_day.size()});
}

/// "Dec  9 2026" and "18:20:05", as compilers write them, become "2026-12-09 18:20". Anything else stays as it is.
/// There is room for both ways: 10 + 1 + 5 characters, or two fields with a blank between them.
[[gnu::noinline]] void add_built(FixedText<FileFacts::kBuiltBytes>& text, Bytes file) {
    constexpr std::size_t kHourAndMinute = 5;
    FixedText<kDate.bytes> date;
    add_field(date, file, kDate);
    const std::size_t month = month_of(date.view());
    if (month != 0) {
        add_day(text, date.view(), month);
    } else {
        add_field(text, file, kDate);
    }
    if (!date.view().empty() && file[kTime.at] != 0) {
        (void)text.append(" ");
    }
    add_field(text, file, {.at = kTime.at, .bytes = month != 0 ? kHourAndMinute : kTime.bytes});
}

[[gnu::noinline]] void take_facts(FileFacts& facts, Bytes file) {
    add_field(facts.version, file, kVersion);
    add_field(facts.project, file, kProject);
    add_built(facts.built, file);
    for (std::size_t i = 0; i < facts.build.size(); ++i) {
        facts.build.at(i) = file[kBuildAt + i];
    }
    facts.is_vendors = facts.project.view() == kVendorsProject;
}

/// As ESP-IDF's bootloader_common_loader.c: the newest one counts only if the file names one.
[[nodiscard]] bool runs_on(const Revision& revision, std::uint16_t oldest, std::uint16_t newest) {
    constexpr std::uint16_t kErased = 0xFFFF;
    const bool names_newest = newest != 0 && newest != kErased && revision.newest_counts;
    return revision.value >= oldest && (!names_newest || revision.value <= newest);
}

/// ESP-IDF refuses a wrong revision too, but only after the slot has been written.
[[nodiscard, gnu::noinline]] bool fits_chip(Bytes bytes, const Thermostat& thermostat) {
    constexpr std::uint16_t kErased = 0xFFFF;
    const std::uint16_t oldest_block = half_word_at(bytes, kOldestBlockAt);
    return half_word_at(bytes, kChipAt) == kEsp32S3 &&
           runs_on(thermostat.chip, half_word_at(bytes, kOldestChipAt), half_word_at(bytes, kNewestChipAt)) &&
           runs_on(thermostat.efuse_block, oldest_block == kErased ? 0 : oldest_block,
                   half_word_at(bytes, kNewestBlockAt));
}

/// What the file is by its first bytes: everything before its description can be read.
[[nodiscard, gnu::noinline]] FileFault kind_fault(Bytes head, std::size_t file_bytes, std::size_t slot_bytes) {
    if (file_bytes > slot_bytes) {
        return FileFault::Size;
    }
    if (is_for_stm32(head)) {
        return FileFault::Stm32;
    }
    if (has_at(head, 0, kGzipMark) || has_at(head, 0, kZipMark)) {
        return FileFault::Packed;
    }
    if (is_image(head) && is_described(head)) {
        return FileFault::None;
    }
    return is_image(head) && has_at(head, kPartitionsAt, kPartitionsMark) ? FileFault::Full : FileFault::NotFirmware;
}

/// Where the parts of an image lie, by its own header.
struct Layout {
    FileFault fault = FileFault::None;
    std::size_t digest_at = 0;     ///< everything before it goes into the SHA-256
    std::uint8_t outside_sum = 0;  ///< exclusive or of the bytes before digest_at that belong to no segment
};

[[nodiscard]] std::uint8_t exclusive_or(Bytes bytes) {
    return std::accumulate(bytes.begin(), bytes.end(), std::uint8_t{0},
                           [](std::uint8_t sum, std::uint8_t byte) { return static_cast<std::uint8_t>(sum ^ byte); });
}

/// ESP-IDF, esp_image_format.c: lengths are whole words below 16 MB, and what is read through the cache lies at the
/// same place within its page of 64 KB in flash and in the address range. Both slots begin at the start of a page.
[[nodiscard]] bool is_segment_possible(std::uint32_t address, std::size_t length, std::size_t data_at) {
    constexpr std::size_t kTooLong = 0x1000000;
    constexpr std::size_t kPageBytes = 0x10000;
    constexpr Range kMappedData = {.from = 0x3C000000, .to = 0x3E000000};
    constexpr Range kMappedCode = {.from = 0x42000000, .to = 0x44000000};
    const bool is_mapped = contains(kMappedData, address) || contains(kMappedCode, address);
    return length % sizeof(std::uint32_t) == 0 && length < kTooLong &&
           (!is_mapped || address % kPageBytes == data_at % kPageBytes);
}

/// Header, segments, then up to the next multiple of 16 bytes with the simple checksum as the last one, then the
/// SHA-256.
[[nodiscard, gnu::noinline]] Layout layout_of(Bytes file) {
    constexpr std::size_t kSegmentHeaderBytes = 8;
    constexpr std::size_t kMostSegments = 16;
    constexpr std::size_t kPadding = 16;
    const std::size_t segments = file[kSegmentCountAt];
    if (segments == 0 || segments > kMostSegments) {
        return {.fault = FileFault::Damaged};
    }
    Layout layout{.outside_sum = exclusive_or(file.first(kHeaderBytes))};
    std::size_t end = kHeaderBytes;
    for (std::size_t i = 0; i < segments; ++i) {
        if (file.size() - end < kSegmentHeaderBytes) {
            return {.fault = FileFault::Cut};
        }
        const Bytes header = file.subspan(end, kSegmentHeaderBytes);
        const std::size_t length = word_at(header, sizeof(std::uint32_t));
        end += kSegmentHeaderBytes;
        if (!is_segment_possible(word_at(header, 0), length, end)) {
            return {.fault = FileFault::Damaged};
        }
        if (file.size() - end < length) {
            return {.fault = FileFault::Cut};
        }
        layout.outside_sum ^= exclusive_or(header);
        end += length;
    }
    layout.digest_at = ((end / kPadding) + 1) * kPadding;
    if (file.size() < layout.digest_at + kDigestBytes) {
        return {.fault = FileFault::Cut};
    }
    layout.outside_sum ^= exclusive_or(file.subspan(end, layout.digest_at - 1 - end));
    return layout;
}

// Where a file of the vendor holds the number of the unit it was made for (F08, section 7).
constexpr std::array<std::uint8_t, 3> kBeforeNumber = {0x23, 0x40, 0x29};
constexpr std::array<std::uint8_t, 3> kAfterNumber = {0x67, 0x3F, 0x24};

}  // namespace

static_assert(kDescribedBytes == kDescriptionAt + kDescriptionBytes);

bool read_facts(Bytes head, FileFacts& facts) {
    facts = {};
    if (!is_image(head) || !is_described(head)) {
        return false;
    }
    take_facts(facts, head);
    return true;
}

void check_head(Bytes head, std::size_t file_bytes, const Thermostat& thermostat, FileReport& report) {
    report.fault = kind_fault(head, file_bytes, thermostat.slot_bytes);
    if (report.fault != FileFault::None) {
        return;
    }
    take_facts(report.facts, head);
    if (!fits_chip(head, thermostat)) {
        report.fault = FileFault::Chip;
    } else if (!report.facts.is_vendors && report.facts.project.view() != thermostat.project) {
        report.fault = FileFault::Project;
    } else if (head[kHasDigestAt] != 1) {
        report.fault = FileFault::NoSum;
    }
}

FileCheck::FileCheck(Bytes file, const Thermostat& thermostat) : file_(file), number_(thermostat.number) {
    constexpr std::uint8_t kSumStart = 0xEF;
    check_head(file, file.size(), thermostat, report_);
    if (report_.fault == FileFault::None) {
        const Layout layout = layout_of(file);
        report_.fault = layout.fault;
        digest_at_ = layout.digest_at;
        sum_ = kSumStart ^ layout.outside_sum;
    }
}

bool FileCheck::advance(std::size_t most_bytes) {
    if (done_ != digest_at_) {
        const std::size_t end = done_ + std::min(most_bytes, digest_at_ - done_);
        const Bytes step = file_.subspan(done_, end - done_);
        digest_.add(step);
        sum_ ^= exclusive_or(step);
        if (report_.facts.is_vendors) {
            look_for_number(done_, end);
        }
        done_ = end;
        if (done_ != digest_at_) {
            return false;
        }
        finish();
    }
    return true;
}

/// Looks at the places that begin in this step; they may end behind it.
void FileCheck::look_for_number(std::size_t from, std::size_t to) {
    for (std::size_t at = from; at < to; ++at) {
        const std::size_t number_at = at + kBeforeNumber.size();
        if (file_[at] == kBeforeNumber.front() && has_at(file_, at, kBeforeNumber) &&
            has_at(file_, number_at + number_.size(), kAfterNumber)) {
            ++numbers_found_;
            is_own_number_ = has_at(file_, number_at, number_);
        }
    }
}

void FileCheck::finish() {
    const bool is_known = number_ != UnitNumber{};  // an empty place must not count as equal to an unknown number
    if (sum_ != 0 || !has_at(file_, digest_at_, digest_.finish())) {
        report_.fault = FileFault::Damaged;
    } else if (report_.facts.is_vendors && (!is_known || numbers_found_ != 1 || !is_own_number_)) {
        report_.fault = FileFault::Unit;
    } else {
        report_.facts.size = digest_at_ + kDigestBytes;
    }
}

ChipFileFault check_chip_file(Bytes file) {
    if (is_image(file)) {
        return ChipFileFault::Esp32;
    }
    return is_for_stm32(file) ? ChipFileFault::None : ChipFileFault::Other;
}

}  // namespace ot3::update
