#include "sim/trace.h"

#include <format>
#include <fstream>

namespace ot3::sim {

std::string hex(std::span<const std::uint8_t> bytes) {
    std::string text;
    for (const std::uint8_t byte : bytes) {
        text += std::format("{:02x}", byte);
    }
    return text;
}

void Trace::add(double time_ms, std::string_view task, std::string_view call, std::span<const Field> fields) {
    std::string line = std::format(R"({{"t": {}, "task": "{}", "call": "{}")", time_ms, task, call);
    for (const Field& field : fields) {
        line += std::format(R"(, "{}": )", field.name);
        if (const auto* number = std::get_if<long long>(&field.value)) {
            line += std::to_string(*number);
        } else if (const auto* text = std::get_if<std::string>(&field.value)) {
            line += '"' + *text + '"';
        } else {
            line += "null";
        }
    }
    lines_.push_back(line + "}");
    ++counts_[std::string(call)];
}

std::size_t Trace::count(std::string_view call) const {
    const auto found = counts_.find(call);
    return found == counts_.end() ? 0 : found->second;
}

bool Trace::save(const std::string& path) const {
    std::ofstream file(path);
    for (const std::string& line : lines_) {
        file << line << '\n';
    }
    return file.good();
}

}  // namespace ot3::sim
