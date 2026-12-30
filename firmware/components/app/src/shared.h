#pragma once

#include <utility>

#include "ot3/board/lock.h"
#include "ot3/board/pinned.h"

namespace ot3::app {

/// A value that one task writes and others read, always as one consistent copy.
template <typename Value>
class Shared : private board::Pinned {
public:
    void set(const Value& value) {
        const board::Lock::Use use = lock_.take();
        value_ = value;
    }
    [[nodiscard]] Value get() const {
        const board::Lock::Use use = lock_.take();
        return value_;
    }
    /// The same without a copy on the stack.
    void read(Value& target) const {
        const board::Lock::Use use = lock_.take();
        target = value_;
    }
    /// Gives the value away and leaves an empty one: for messages of which only the last one counts.
    [[nodiscard]] Value take() {
        const board::Lock::Use use = lock_.take();
        return std::exchange(value_, Value{});
    }

private:
    mutable board::Lock lock_;
    Value value_{};
};

}  // namespace ot3::app
