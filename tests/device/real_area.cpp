#include "real_area.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <stdexcept>
#include <utility>

#include "nvs_storage.hpp"

namespace ot3::test {
namespace {

constexpr std::size_t kSectorBytes = 4096;

std::size_t next_number() {
    static std::size_t last = 0;
    return ++last;
}

class Flash final : public nvs::Partition {
public:
    explicit Flash(AreaBytes content) : content_(std::move(content)) {}

    [[nodiscard]] const AreaBytes& content() const { return content_; }
    [[nodiscard]] const std::vector<FlashChange>& changes() const { return changes_; }

    const char* get_partition_name() override { return "nvs"; }
    esp_err_t read_raw(std::size_t from, void* to, std::size_t size) override {
        std::copy_n(content_.begin() + static_cast<std::ptrdiff_t>(from), size, static_cast<std::uint8_t*>(to));
        return ESP_OK;
    }
    esp_err_t read(std::size_t from, void* to, std::size_t size) override { return read_raw(from, to, size); }
    esp_err_t write_raw(std::size_t to, const void* from, std::size_t size) override {
        const auto* const bytes = static_cast<const std::uint8_t*>(from);
        changes_.push_back(
            {.number = next_number(), .at = to, .size = size, .written = AreaBytes(bytes, bytes + size)});
        for (std::size_t i = 0; i < size; ++i) {
            content_[to + i] &= bytes[i];  // writing only clears bits
        }
        return ESP_OK;
    }
    esp_err_t write(std::size_t to, const void* from, std::size_t size) override { return write_raw(to, from, size); }
    esp_err_t erase_range(std::size_t from, std::size_t size) override {
        constexpr std::uint8_t kErased = 0xFF;
        changes_.push_back({.number = next_number(), .at = from, .size = size, .written = {}});
        std::fill_n(content_.begin() + static_cast<std::ptrdiff_t>(from), size, kErased);
        return ESP_OK;
    }
    std::uint32_t get_address() override { return 0; }
    std::uint32_t get_size() override { return static_cast<std::uint32_t>(content_.size()); }
    bool get_readonly() override { return false; }

private:
    AreaBytes content_;
    std::vector<FlashChange> changes_;
};

constexpr std::array<std::pair<char, nvs::ItemType>, 6> kTypes{{
    {'b', nvs::ItemType::U8},
    {'i', nvs::ItemType::I32},
    {'u', nvs::ItemType::U32},
    {'l', nvs::ItemType::I64},
    {'s', nvs::ItemType::SZ},
    {'x', nvs::ItemType::BLOB},
}};

nvs::ItemType type_of(char letter) {
    const auto* const found = std::ranges::find(kTypes, letter, &std::pair<char, nvs::ItemType>::first);
    if (found == kTypes.end()) {
        throw std::runtime_error(std::string("no such type of an entry: ") + letter);
    }
    return found->second;
}

}  // namespace

struct RealArea::Library {
    explicit Library(AreaBytes content) : flash(std::move(content)), storage(&flash) {}
    Flash flash;
    nvs::Storage storage;
};

RealArea::RealArea(AreaBytes content) : library_(std::make_unique<Library>(std::move(content))) {
    start_error_ =
        library_->storage.init(0, static_cast<std::uint32_t>(library_->flash.content().size() / kSectorBytes));
}
RealArea::~RealArea() = default;

int RealArea::open(const std::string& space) {
    std::uint8_t index = 0;
    return library_->storage.createOrOpenNamespace(space.c_str(), true, index);
}

int RealArea::write(const std::string& space, char type, const std::string& key, const void* content,
                    std::size_t size) {
    std::uint8_t index = 0;
    const int error = library_->storage.createOrOpenNamespace(space.c_str(), true, index);
    return error != ESP_OK ? error : library_->storage.writeItem(index, type_of(type), key.c_str(), content, size);
}

int RealArea::erase(const std::string& space, const std::string& key) {
    std::uint8_t index = 0;
    const int error = library_->storage.createOrOpenNamespace(space.c_str(), true, index);
    return error != ESP_OK ? error : library_->storage.eraseItem(index, key.c_str());
}

int RealArea::erase_all(const std::string& space) {
    std::uint8_t index = 0;
    const int error = library_->storage.createOrOpenNamespace(space.c_str(), true, index);
    return error != ESP_OK ? error : library_->storage.eraseNamespace(index);
}

std::vector<AreaEntry> RealArea::entries() {
    std::vector<AreaEntry> found;
    nvs_opaque_iterator_t at{};
    at.type = NVS_TYPE_ANY;
    at.storage = &library_->storage;
    for (bool more = library_->storage.findEntry(&at, nullptr); more; more = library_->storage.nextEntry(&at)) {
        const auto listed = static_cast<nvs::ItemType>(at.entry_info.type);  // of a blob it is the type of its parts
        const auto type = listed == nvs::ItemType::BLOB_DATA ? nvs::ItemType::BLOB : listed;
        const auto* const letter = std::ranges::find(kTypes, type, &std::pair<char, nvs::ItemType>::second);
        if (letter == kTypes.end()) {
            continue;  // of another type than any setting: Wi-Fi library
        }
        std::uint8_t index = 0;
        std::size_t size = sizeof(std::uint64_t);
        const bool has_size = type == nvs::ItemType::SZ || type == nvs::ItemType::BLOB;
        esp_err_t error = library_->storage.createOrOpenNamespace(at.entry_info.namespace_name, false, index);
        if (error == ESP_OK && has_size) {
            error = library_->storage.getItemDataSize(index, type, at.entry_info.key, size);
        } else {
            size = type == nvs::ItemType::U8    ? 1
                   : type == nvs::ItemType::I64 ? sizeof(std::int64_t)
                                                : sizeof(std::int32_t);
        }
        AreaBytes content(size);
        if (error == ESP_OK) {
            error = library_->storage.readItem(index, type, at.entry_info.key, content.data(), content.size());
        }
        if (error != ESP_OK) {
            throw std::runtime_error(std::string("cannot be read: ") + at.entry_info.key);
        }
        found.push_back({.space = at.entry_info.namespace_name,
                         .key = at.entry_info.key,
                         .type = letter->first,
                         .content = content});
    }
    return found;
}

const AreaBytes& RealArea::content() const {
    return library_->flash.content();
}
const std::vector<FlashChange>& RealArea::changes() const {
    return library_->flash.changes();
}

}  // namespace ot3::test
