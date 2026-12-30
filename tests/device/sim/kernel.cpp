#include "sim/kernel.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace ot3::sim {
namespace {

constexpr std::uint64_t kMicrosecondsPerMs = 1000;
Kernel* active_kernel = nullptr;

}  // namespace

Kernel::Kernel(Trace& trace) : trace_(trace) {
    if (active_kernel != nullptr) {
        throw std::logic_error("two simulations at once");
    }
    active_kernel = this;
}

Kernel::~Kernel() {
    {
        std::unique_lock lock(mutex_);
        stopping_ = true;
        for (const auto& task : tasks_) {
            if (!task->finished) {
                running_ = task.get();
                task->turn.notify_one();
                test_turn_.wait(lock, [this] { return running_ == nullptr; });
            }
        }
    }
    for (const auto& task : tasks_) {
        task->thread.join();
    }
    active_kernel = nullptr;
}

Kernel& Kernel::current() {
    if (active_kernel == nullptr) {
        throw std::logic_error("no simulation is running");
    }
    return *active_kernel;
}

double Kernel::now_ms() const {
    return static_cast<double>(now_us_) / static_cast<double>(kMicrosecondsPerMs);
}

void Kernel::record(std::string_view call, std::initializer_list<Field> fields) {
    record(call, std::span(fields.begin(), fields.size()));
}

void Kernel::record(std::string_view call, std::span<const Field> fields) {
    std::string_view task = "start";
    if (in_event_) {
        task = "interrupt";
    } else if (running_ != nullptr) {
        task = running_->name;
    }
    trace_.add(now_ms(), task, call, fields);
}

void Kernel::at(double time_ms, std::function<void()> event) {
    events_.emplace(static_cast<std::uint64_t>(std::llround(time_ms * static_cast<double>(kMicrosecondsPerMs))),
                    std::move(event));
}

void Kernel::start_main(std::function<void()> body) {
    create_task("main", 1, std::move(body));
}

Task& Kernel::create_task(std::string name, int priority, std::function<void()> body) {
    Task& task = *tasks_.emplace_back(std::make_unique<Task>());
    task.name = std::move(name);
    task.priority = priority;
    task.thread = std::thread([this, &task, body = std::move(body)] { thread_body(task, body); });
    let_others_run();
    return task;
}

void Kernel::thread_body(Task& task, const std::function<void()>& body) {
    std::unique_lock lock(mutex_);
    try {
        wait_for_turn(task, lock);
        lock.unlock();
        body();
        throw std::logic_error("a task must not return: " + task.name);
    } catch (const Stop&) {
        if (!lock.owns_lock()) {
            lock.lock();
        }
    }
    task.finished = true;
    if (stopping_) {
        running_ = nullptr;
        test_turn_.notify_one();
    } else {
        give_up_turn();
    }
}

void Kernel::wait_for_turn(Task& task, std::unique_lock<std::mutex>& lock) {
    task.turn.wait(lock, [this, &task] { return running_ == &task; });
    if (stopping_) {
        throw Stop{};
    }
}

Task* Kernel::next_ready() {
    Task* best = nullptr;
    for (const auto& task : tasks_) {
        const bool waits = task->wake_us.has_value() || task->ready;
        const bool time_is_up = task->wake_us.has_value() && *task->wake_us <= now_us_;
        if (task->finished || (waits && !time_is_up && !(task->ready && task->ready()))) {
            continue;
        }
        if (best == nullptr || task->priority > best->priority) {
            best = task.get();
        }
    }
    return best;
}

void Kernel::run_event() {
    const auto first = events_.begin();
    const std::function<void()> event = std::move(first->second);
    events_.erase(first);
    in_event_ = true;
    event();
    in_event_ = false;
}

/// Goes to the next moment at which something happens. False if that is not before the end of the run.
bool Kernel::advance_clock() {
    std::uint64_t next = end_us_;
    for (const auto& task : tasks_) {
        if (!task->finished && task->wake_us.has_value()) {
            next = std::min(next, *task->wake_us);
        }
    }
    if (!events_.empty()) {
        next = std::min(next, events_.begin()->first);
    }
    now_us_ = std::max(now_us_, next);
    if (now_us_ >= end_us_) {
        return false;
    }
    while (!events_.empty() && events_.begin()->first <= now_us_) {
        run_event();
    }
    return true;
}

void Kernel::give_up_turn() {
    Task* next = next_ready();
    while (next == nullptr && advance_clock()) {
        next = next_ready();
    }
    running_ = next;
    if (next != nullptr) {
        next->turn.notify_one();
    } else {
        test_turn_.notify_one();
    }
}

void Kernel::run_until(std::uint32_t end_ms) {
    std::unique_lock lock(mutex_);
    end_us_ = end_ms * kMicrosecondsPerMs;
    give_up_turn();
    test_turn_.wait(lock, [this] { return running_ == nullptr; });
}

bool Kernel::wait_for(std::function<bool()> ready, std::optional<std::uint32_t> limit_ms) {
    std::unique_lock lock(mutex_);
    Task& self = *running_;
    self.ready = std::move(ready);
    if (limit_ms.has_value()) {
        self.wake_us = now_us_ + (*limit_ms * kMicrosecondsPerMs);
    }
    give_up_turn();
    wait_for_turn(self, lock);
    self.wake_us.reset();
    const std::function<bool()> condition = std::exchange(self.ready, nullptr);
    return condition && condition();
}

void Kernel::sleep_ms(std::uint32_t milliseconds) {
    wait_for(nullptr, milliseconds);
}

void Kernel::let_others_run() {
    if (running_ == nullptr || in_event_ || stopping_) {
        return;
    }
    std::unique_lock lock(mutex_);
    Task& self = *running_;
    const Task* next = next_ready();
    if (next != nullptr && next->priority > self.priority) {
        give_up_turn();
        wait_for_turn(self, lock);
    }
}

void Kernel::lock_was_given_back() {
    if (after_give_ && !in_after_give_) {
        in_after_give_ = true;
        after_give_();
        in_after_give_ = false;
    }
}

void Kernel::end_task() {
    throw Stop{};
}

}  // namespace ot3::sim
