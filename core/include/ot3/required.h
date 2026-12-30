#pragma once

#include <concepts>

namespace ot3 {

/// A field without a default: whoever fills the struct has to give it. With it no compiler takes the struct with the
/// field left out, nor `T x;`, `T x{};` or an `emplace()` without values.
template <typename T>
class Required {
public:
    // cppcheck-suppress noExplicitConstructor  ; it is given like the plain value
    explicit(false) constexpr Required(T value) : value_(value) {}
    /// No number for a bool: in a plain field the compiler refuses that, in a constructor it would take it silently.
    template <typename Given>
        requires(std::same_as<T, bool> && !std::same_as<Given, bool>)
    explicit(false) Required(Given) = delete;
    // NOLINTNEXTLINE(cppcoreguidelines-explicit-constructor,misc-explicit-constructor): it is read like the plain value
    constexpr operator T() const { return value_; }

private:
    T value_{};  // the only constructor replaces it
};

}  // namespace ot3
