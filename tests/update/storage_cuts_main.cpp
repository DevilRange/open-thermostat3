// Power cuts in the storage library of the build for the house (ESP-IDF 5.5.7 with Espressif's repair, B166), for
// tools/hw/moving_cases.py.
//
//     storage_cuts AREA WRITES RESULT
//     storage_cuts --commit
//
// AREA is the content of a storage area. WRITES has one write per line: namespace, function of ESP-IDF, key, content in
// hex ("-" for none). Each write is cut at every change of the flash in three ways, then the storage starts again.
//
// RESULT has for each write one record without a cut (step 0) and one for each cut: number of the write, step, way of
// the cut and error, 32 bits each, then the content of the area after that start.
#include <array>
#include <cstdint>
#include <exception>
#include <fstream>
#include <iostream>
#include <iterator>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "commit.h"
#include "nvs_storage.hpp"

namespace {

using Bytes = std::vector<std::uint8_t>;

constexpr std::size_t kSectorBytes = 4096;

struct PowerCut {};

/// What the interrupted change leaves behind: the same three ways as in tools/re/nvsreal.py for the original's library.
enum class Way : std::int32_t {
    Nothing,  ///< as before
    Half,     ///< the first half is done
    Bits,     ///< a write: the first half; an erase: some bits are set, others not
};

class Area final : public nvs::Partition {
public:
    explicit Area(Bytes content) : content_(std::move(content)) {}

    [[nodiscard]] const Bytes& content() const { return content_; }
    void place(const Bytes& content) { content_ = content; }
    [[nodiscard]] int changes() const { return changes_; }
    /// The power goes at the change with this number, counted from 1. 0: it stays on.
    void cut_power_at(int change, Way way) {
        changes_ = 0;
        cut_ = change;
        way_ = way;
    }

    const char* get_partition_name() override { return "nvs"; }
    esp_err_t read_raw(std::size_t from, void* to, std::size_t size) override {
        std::copy_n(content_.begin() + static_cast<std::ptrdiff_t>(from), size, static_cast<std::uint8_t*>(to));
        return ESP_OK;
    }
    esp_err_t read(std::size_t from, void* to, std::size_t size) override { return read_raw(from, to, size); }
    esp_err_t write_raw(std::size_t to, const void* from, std::size_t size) override {
        const auto* const bytes = static_cast<const std::uint8_t*>(from);
        const bool is_cut = ++changes_ == cut_;
        const std::size_t done = !is_cut ? size : way_ == Way::Nothing ? 0 : size / 2;
        for (std::size_t i = 0; i < done; ++i) {
            content_[to + i] &= bytes[i];  // writing only clears bits
        }
        stop_if(is_cut);
        return ESP_OK;
    }
    esp_err_t write(std::size_t to, const void* from, std::size_t size) override { return write_raw(to, from, size); }
    esp_err_t erase_range(std::size_t from, std::size_t size) override {
        constexpr std::uint8_t kSomeBits = 0xA5;
        const bool is_cut = ++changes_ == cut_;
        for (std::size_t i = 0; i < size; ++i) {
            if (!is_cut || (way_ == Way::Half && i < size / 2)) {
                content_[from + i] = 0xFF;
            } else if (way_ == Way::Bits) {
                content_[from + i] |= kSomeBits;
            }
        }
        stop_if(is_cut);
        return ESP_OK;
    }
    std::uint32_t get_address() override { return 0; }
    std::uint32_t get_size() override { return static_cast<std::uint32_t>(content_.size()); }
    bool get_readonly() override { return false; }

private:
    static void stop_if(bool is_cut) {
        if (is_cut) {
            throw PowerCut{};
        }
    }

    Bytes content_;
    int changes_ = 0;
    int cut_ = 0;
    Way way_ = Way::Nothing;
};

struct Write {
    std::string space;
    std::string function;
    std::string key;
    Bytes content;
};

Bytes from_hex(const std::string& text) {
    constexpr int kHex = 16;
    Bytes bytes;
    for (std::size_t i = 0; text != "-" && i + 1 < text.size(); i += 2) {
        bytes.push_back(static_cast<std::uint8_t>(std::stoul(text.substr(i, 2), nullptr, kHex)));
    }
    return bytes;
}

nvs::ItemType type_of(const std::string& function) {
    constexpr std::array<std::pair<const char*, nvs::ItemType>, 6> kTypes{{
        {"nvs_set_u8", nvs::ItemType::U8},
        {"nvs_set_i32", nvs::ItemType::I32},
        {"nvs_set_u32", nvs::ItemType::U32},
        {"nvs_set_i64", nvs::ItemType::I64},
        {"nvs_set_str", nvs::ItemType::SZ},
        {"nvs_set_blob", nvs::ItemType::BLOB},
    }};
    for (const auto& [name, type] : kTypes) {
        if (function == name) {
            return type;
        }
    }
    throw std::runtime_error("unknown function " + function);
}

esp_err_t start(nvs::Storage& storage, Area& area) {
    return storage.init(0, static_cast<std::uint32_t>(area.content().size() / kSectorBytes));
}

/// Starts the storage and makes this one write; the power goes at the given change of the write.
esp_err_t do_write(Area& area, const Write& write, int cut, Way way) {
    nvs::Storage storage(&area);
    std::uint8_t space = 0;
    area.cut_power_at(0, Way::Nothing);
    if (const esp_err_t error = start(storage, area); error != ESP_OK) {
        return error;
    }
    if (const esp_err_t error = storage.createOrOpenNamespace(write.space.c_str(), true, space); error != ESP_OK) {
        return error;
    }
    area.cut_power_at(cut, way);
    if (write.function == "nvs_erase_key") {
        return storage.eraseItem(space, write.key.c_str());
    }
    return storage.writeItem(space, type_of(write.function), write.key.c_str(), write.content.data(),
                             write.content.size());
}

bool is_cut_while_writing(Area& area, const Write& write, int cut, Way way) {
    try {
        static_cast<void>(do_write(area, write, cut, way));
    } catch (const PowerCut&) {
        return true;
    }
    return false;
}

class Result {
public:
    explicit Result(const char* path) : file_(path, std::ios::binary) {}

    void put(int write, int step, Way way, esp_err_t error, const Bytes& content) {
        for (const std::int32_t number : {write, step, static_cast<std::int32_t>(way), std::int32_t{error}}) {
            put_bytes(&number, sizeof(number));
        }
        put_bytes(content.data(), content.size());
    }
    [[nodiscard]] bool is_good() { return file_.flush().good(); }

private:
    void put_bytes(const void* from, std::size_t size) {
        file_.write(static_cast<const char*>(from), static_cast<std::streamsize>(size));
    }

    std::ofstream file_;
};

void cut_everywhere(Area& area, const Write& write, int number, Result& result) {
    const Bytes before = area.content();
    const esp_err_t error = do_write(area, write, 0, Way::Nothing);
    const int steps = area.changes();
    const Bytes done = area.content();
    result.put(number, 0, Way::Nothing, error, done);
    for (int step = 1; step <= steps; ++step) {
        for (const Way way : {Way::Nothing, Way::Half, Way::Bits}) {
            area.place(before);
            if (!is_cut_while_writing(area, write, step, way)) {
                throw std::runtime_error("the power did not go");
            }
            area.cut_power_at(0, Way::Nothing);
            nvs::Storage storage(&area);
            const esp_err_t start_error = start(storage, area);
            result.put(number, step, way, start_error, area.content());
        }
    }
    area.place(done);
}

void run(char** argv) {
    std::ifstream area_file(argv[1], std::ios::binary);
    Area area(Bytes(std::istreambuf_iterator<char>(area_file), {}));
    std::ifstream writes(argv[2]);
    Result result(argv[3]);
    if (area.content().empty() || area.content().size() % kSectorBytes != 0 || !writes) {
        throw std::runtime_error("AREA or WRITES cannot be read");
    }
    int number = 0;
    for (std::string line; std::getline(writes, line); ++number) {
        Write write;
        std::string content;
        std::istringstream(line) >> write.space >> write.function >> write.key >> content;
        write.content = from_hex(content);
        cut_everywhere(area, write, number, result);
    }
    if (!result.is_good()) {
        throw std::runtime_error("RESULT cannot be written");
    }
}

}  // namespace

int main(int argc, char** argv) {
    constexpr int kArguments = 4;
    if (argc == 2 && std::string(argv[1]) == "--commit") {
        std::cout << ot3::test::commit_of_program() << '\n';
        return 0;
    }
    if (argc != kArguments) {
        std::cerr << "usage: storage_cuts AREA WRITES RESULT\n";
        return 2;
    }
    try {
        run(argv);
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}
