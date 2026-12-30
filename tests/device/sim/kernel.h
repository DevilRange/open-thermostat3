#pragma once

#include <condition_variable>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "sim/trace.h"

namespace ot3::sim {

/// A task of the simulated FreeRTOS. Each one is a thread, but only one of all threads runs at any moment.
struct Task {
    std::string name;
    int priority = 0;
    std::uint32_t notifications = 0;
    unsigned mutexes = 0;  ///< that it has now
    bool finished = false;
    std::optional<std::uint64_t> wake_us;  ///< set while it sleeps or waits with a time limit
    std::function<bool()> ready;           ///< set while it waits for something else than time
    std::condition_variable turn;
    std::thread thread;
};

/// Runs the firmware's tasks on the PC with a clock of its own: code takes no time, only waits do, as in the traces of
/// spec 05e. The next task to run is the one with the highest priority; cores and time slices are not modelled.
class Kernel {
public:
    explicit Kernel(Trace& trace);
    Kernel(const Kernel&) = delete;
    Kernel& operator=(const Kernel&) = delete;
    Kernel(Kernel&&) = delete;
    Kernel& operator=(Kernel&&) = delete;
    /// Ends all tasks: the call in which each of them waits throws, which unwinds it.
    ~Kernel();

    /// The kernel that the simulated ESP-IDF functions talk to. There is one at a time.
    [[nodiscard]] static Kernel& current();

    // For the test
    /// Runs `body` as task `main`, with everything it starts, as soon as run_until() is called.
    void start_main(std::function<void()> body);
    /// Goes on until the clock reaches `end_ms`. Can be called again with a later time.
    void run_until(std::uint32_t end_ms);
    /// Something from outside at a certain time, for example an edge at a pin.
    void at(double time_ms, std::function<void()> event);
    /// The clock of esp_timer starts here, so that a test can go over the wrap of the milliseconds.
    void set_boot_time_us(std::uint64_t time_us) { boot_us_ = time_us; }
    /// Runs each time a lock was given back, but not for the locks that it takes itself: to try there what another task
    /// could do. Empty: nothing runs.
    void after_each_give(std::function<void()> hook) { after_give_ = std::move(hook); }

    // For the simulated functions
    [[nodiscard]] std::uint64_t timer_us() const { return boot_us_ + now_us_; }
    [[nodiscard]] double now_ms() const;
    void record(std::string_view call, std::initializer_list<Field> fields = {});
    void record(std::string_view call, std::span<const Field> fields);
    Task& create_task(std::string name, int priority, std::function<void()> body);
    void sleep_ms(std::uint32_t milliseconds);
    /// Waits until `ready` or the time limit; returns whether it became ready.
    bool wait_for(std::function<bool()> ready, std::optional<std::uint32_t> limit_ms);
    /// Lets a task run at once that has a higher priority than the present one.
    void let_others_run();
    [[noreturn]] void end_task();
    void lock_was_given_back();
    [[nodiscard]] Task* running() const { return running_; }
    /// The running task has one, so another one may have to wait for it.
    [[nodiscard]] bool has_mutex() const { return running_ != nullptr && running_->mutexes > 0; }

private:
    struct Stop {};  // thrown into a task that has to end

    void thread_body(Task& task, const std::function<void()>& body);
    void give_up_turn();  // these two need the mutex
    void wait_for_turn(Task& task, std::unique_lock<std::mutex>& lock);
    [[nodiscard]] Task* next_ready();
    [[nodiscard]] bool advance_clock();
    void run_event();

    Trace& trace_;
    std::mutex mutex_;
    std::condition_variable test_turn_;
    std::vector<std::unique_ptr<Task>> tasks_;
    std::multimap<std::uint64_t, std::function<void()>> events_;
    Task* running_ = nullptr;  // null: the test itself
    std::uint64_t now_us_ = 0;
    std::uint64_t end_us_ = 0;
    std::uint64_t boot_us_ = 0;
    std::function<void()> after_give_;
    bool in_after_give_ = false;
    bool in_event_ = false;
    bool stopping_ = false;
};

}  // namespace ot3::sim
