#pragma once

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace ot3::sim {

/// Value of a field in a trace: a whole number, text, or nothing.
using Value = std::variant<long long, std::string, std::nullptr_t>;
struct Field {
    std::string_view name;
    Value value;
};

/// Bytes as in the vectors of spec 05e: lower-case hex digits without gaps.
[[nodiscard]] std::string hex(std::span<const std::uint8_t> bytes);

/// Records the hardware calls of the firmware as JSON lines, the form that tools/hw/compare_traces.py reads.
class Trace {
public:
    void add(double time_ms, std::string_view task, std::string_view call, std::span<const Field> fields);

    [[nodiscard]] const std::vector<std::string>& lines() const { return lines_; }
    [[nodiscard]] std::size_t count(std::string_view call) const;
    [[nodiscard]] bool save(const std::string& path) const;

private:
    std::vector<std::string> lines_;
    std::map<std::string, std::size_t, std::less<>> counts_;
};

}  // namespace ot3::sim
