#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

#include "ot3/json_reader.h"

namespace ot3::settings {

/// The fields of a request whose value could not be taken although everything else was, for the answer. See
/// SettingsDeviations::left_out_told.
class NotTaken {
public:
    /// Notes the field unless its value was taken or there was none: `null` counts as not given.
    void note(const char* name, const JsonValue& sent, bool taken);

    void forget_all() { count_ = 0; }

    /// The first ones.
    [[nodiscard]] std::span<const char* const> names() const;
    /// How many there are besides names().
    [[nodiscard]] std::size_t others() const { return count_ - names().size(); }

private:
    static constexpr std::size_t kNamed = 5;
    std::array<const char*, kNamed> names_{};  // constants of the program; short, because this is part of every outcome
    std::uint8_t count_ = 0;
};

}  // namespace ot3::settings
