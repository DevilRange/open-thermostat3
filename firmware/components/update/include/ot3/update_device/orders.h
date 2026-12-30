#pragma once

#include "ot3/update/progress.h"
#include "ot3/update/state_text.h"
#include "ot3/update/update_lock.h"
#include "ot3/update_device/upload.h"

namespace ot3::update {

/// What every task may ask of the task `OTA`.
class Orders {
public:
    Orders() = default;
    Orders(const Orders&) = delete;
    Orders& operator=(const Orders&) = delete;
    Orders(Orders&&) = delete;
    Orders& operator=(Orders&&) = delete;

    [[nodiscard]] virtual UpdateLock& lock() = 0;
    /// Before receive() and go_back(), with lock(): from true until the lock is given back the task is there. False: no
    /// memory for its stack.
    [[nodiscard]] virtual bool make_ready() = 0;
    /// The caller has lock() as File and leaves it to the task, together with the request. After make_ready().
    virtual void receive(Upload& upload) = 0;
    /// The caller has lock() as GoingBack and leaves it to the task, together with the request. After make_ready().
    virtual void go_back(Request& request) = 0;
    virtual void close_notice() = 0;
    /// True if it is known what is in the other slot. Else the task looks for it.
    [[nodiscard]] virtual bool look_for_previous() = 0;
    [[nodiscard]] virtual UpdateState state() const = 0;
    [[nodiscard]] virtual Progress::Text progress_text() const = 0;

protected:
    ~Orders() = default;
};

}  // namespace ot3::update
