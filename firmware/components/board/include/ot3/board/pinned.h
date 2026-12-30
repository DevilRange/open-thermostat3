#pragma once

namespace ot3::board {

/// Base of everything whose address a driver, a task or an interrupt keeps: no copies, no moves.
class Pinned {
public:
    Pinned(const Pinned&) = delete;
    Pinned& operator=(const Pinned&) = delete;
    Pinned(Pinned&&) = delete;
    Pinned& operator=(Pinned&&) = delete;

protected:
    Pinned() = default;
    ~Pinned() = default;
};

}  // namespace ot3::board
