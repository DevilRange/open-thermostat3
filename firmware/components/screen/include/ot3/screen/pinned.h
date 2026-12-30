#pragma once

namespace ot3::screen {

// Base of classes whose address LVGL holds for its events: they can be neither copied nor moved.
class Pinned {
public:
    Pinned(const Pinned&) = delete;
    Pinned(Pinned&&) = delete;
    Pinned& operator=(const Pinned&) = delete;
    Pinned& operator=(Pinned&&) = delete;

protected:
    Pinned() = default;
    ~Pinned() = default;
};

}  // namespace ot3::screen
