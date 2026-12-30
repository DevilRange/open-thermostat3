// What several tasks share, on real threads that run at the same time: jobs for the main loop, copies, questions and
// answers of the boiler. ThreadSanitizer finds data that two tasks touch without a lock; the checks find lost and
// doubled work.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <thread>
#include <vector>

#include "boiler_part.h"
#include "boiler_task.h"
#include "job_desk.h"
#include "ot3/board/stm_link.h"
#include "ot3/board/time.h"
#include "ot3/network/unit.h"
#include "ot3/stm_receiver.h"
#include "shared.h"
#include "threads/free_rtos.h"
#include "traffic_log.h"

namespace {

using ot3::board::now_ms;
using ot3::board::wait_ms;

/// Threads that a test starts and that end by themselves.
class Helpers {
public:
    void start(std::function<void()> body) { threads_.emplace_back(std::move(body)); }
    void join() {
        for (std::thread& thread : threads_) {
            thread.join();
        }
        threads_.clear();
    }

private:
    std::vector<std::thread> threads_;
};

/// As from the STM32: "answer of the boiler" with this word (spec 02, 4.3).
std::vector<std::uint8_t> answer_frame(std::uint32_t word) {
    std::vector<std::uint8_t> frame{0xA0, 0x00, 0x05};
    for (unsigned byte = 0; byte < 4; ++byte) {
        const unsigned value = (word >> (8U * byte)) & 0xFFU;
        frame.push_back(static_cast<std::uint8_t>(value >> 4U));
        frame.push_back(static_cast<std::uint8_t>(value & 0xFU));
    }
    frame.insert(frame.end(), {0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x60});
    return frame;
}

/// Stands for BoilerSide of core/. Its members have no lock: only the task `OT` may touch them (B131).
class Work final : public ot3::app::BoilerWork {
public:
    void take_answer(std::uint32_t /*now_ms*/, const ot3::link::OpenThermAnswer& answer) override {
        in_order = in_order && answer.word > last_word;
        last_word = answer.word;
        ++answers;
    }
    Pass pass(std::uint32_t /*now_ms*/) override {
        ++questions;
        most_open = std::max(most_open, questions - answers);  // reads what the answers change, as the real one does
        return {.send = true, .word = questions, .sleep_ms = 20};
    }

    std::uint32_t questions = 0;
    std::uint32_t answers = 0;
    std::uint32_t last_word = 0;
    std::uint32_t most_open = 0;
    bool in_order = true;
};

}  // namespace

TEST_CASE("every job that is reported as done has run once, every other one never") {
    constexpr int kTasks = 4;
    constexpr int kJobs = 300;
    ot3::app::JobDesk desk;
    int runs = 0;  // belongs to the main loop, as the settings do
    std::atomic<int> done = 0;
    std::atomic<int> working = kTasks;
    Helpers helpers;
    std::atomic<bool> open = false;
    helpers.start([&] {
        desk.open();
        open = true;
        for (int pass = 0; working > 0; ++pass) {
            desk.work();
            // Now and then it stands still for about as long as the others wait, so that both ends of a wait meet.
            wait_ms(pass % 100 == 99 ? 10'000 : 5);
        }
    });
    for (int task = 0; task < kTasks; ++task) {
        helpers.start([&] {
            while (!open) {
                wait_ms(1);
            }
            for (int job = 0; job < kJobs; ++job) {
                if (desk.have_done([](void* count) { ++*static_cast<int*>(count); }, &runs)) {
                    ++done;
                }
            }
            --working;
        });
    }
    helpers.join();
    ot3::threads::stop_all();
    CHECK(runs == done);
    CHECK(done > kJobs);
    MESSAGE("jobs done: ", done.load(), " of ", kTasks * kJobs);
}

TEST_CASE("a copy is never half old and half new") {
    ot3::app::Shared<ot3::network::Facts> shared;
    std::atomic<bool> writing = true;
    std::atomic<int> torn = 0;
    Helpers helpers;
    helpers.start([&] {
        for (std::uint32_t i = 1; i <= 20'000; ++i) {
            ot3::network::Facts facts;
            facts.uptime_s = i;
            facts.display_is_on = i % 2 == 0;
            shared.set(facts);
        }
        writing = false;
    });
    for (int reader = 0; reader < 3; ++reader) {
        helpers.start([&] {
            while (writing) {
                const ot3::network::Facts facts = shared.get();
                torn += facts.uptime_s != 0 && facts.display_is_on != (facts.uptime_s % 2 == 0) ? 1 : 0;
            }
        });
    }
    helpers.join();
    ot3::threads::stop_all();
    CHECK(torn == 0);
}

TEST_CASE("each control pass works with settings that belong together, while the main loop changes them (B65)") {
    constexpr std::uint32_t kPasses = 20'000;
    constexpr std::uint32_t kPassMs = 1'000;    // the control works in every one
    constexpr std::uint32_t kPassesOfRun = 40;  // then from the start: nothing answers, so the boiler counts as lost
    const auto boiler = std::make_unique<ot3::app::BoilerPart>();
    const auto tell = [&](std::uint32_t revision) {
        const bool is_even = revision % 2 == 0;
        ot3::control::ControlSettings settings;
        settings.heating.mode = ot3::control::HeatingMode::Manual;
        settings.heating.manual_setpoint_c = is_even ? 45.0F : 55.0F;
        settings.heating.ch_max_c = is_even ? 50.0F : 60.0F;
        ot3::app::BoilerInput input;
        input.orders = ot3::app::first_orders(settings);
        input.orders.revision = revision;
        boiler->tell(input);
    };
    boiler->start(0, {});
    tell(1);
    std::atomic<bool> working = true;
    Helpers helpers;
    helpers.start([&] {  // the main loop
        for (std::uint32_t revision = 2; working; ++revision) {
            tell(revision);
            static_cast<void>(boiler->state());
        }
    });
    std::uint32_t even = 0;
    std::uint32_t odd = 0;
    for (std::uint32_t pass = 0; pass < kPasses; ++pass) {
        const std::uint32_t now_ms = pass * kPassMs;
        if (pass % kPassesOfRun == 0) {
            boiler->start(now_ms, {});
        }
        static_cast<void>(boiler->pass(now_ms));
        const ot3::app::BoilerState state = boiler->state();
        even += state.flow_target_c == 45.0F && state.flow_cap_c == 50.0F ? 1U : 0U;
        odd += state.flow_target_c == 55.0F && state.flow_cap_c == 60.0F ? 1U : 0U;
    }
    working = false;
    helpers.join();
    ot3::threads::stop_all();
    CHECK(even + odd == kPasses);
    CHECK(even > 100);
    CHECK(odd > 100);
    MESSAGE("passes with the even settings ", even, ", with the odd ones ", odd);
}

TEST_CASE("questions and answers of the boiler, with the display and an interrupt in between") {
    constexpr std::uint32_t kEnoughQuestions = 1'000;
    ot3::board::StmLink stm({});
    Work work;
    ot3::app::BoilerTask boiler(stm, work);
    std::atomic<bool> running = true;
    std::atomic<std::uint32_t> handed_over = 0;
    stm.start();
    boiler.set_up();
    Helpers helpers;
    helpers.start([&] {  // the main loop
        ot3::link::FrameReceiver receiver;
        std::array<std::uint8_t, 256> buffer{};
        while (running) {
            for (const std::uint8_t byte : stm.receive(buffer)) {
                const auto frame = receiver.push(byte);
                const auto answer = frame ? ot3::link::decode_opentherm_answer(*frame) : std::nullopt;
                if (answer) {
                    boiler.hand_over(now_ms(), *answer);
                    ++handed_over;
                }
            }
            wait_ms(5);
        }
    });
    helpers.start([&] {  // the STM32
        std::uint32_t answered = 0;
        while (running) {
            if (ot3::threads::questions_to_stm32() > answered) {
                ++answered;
                const std::vector<std::uint8_t> frame = answer_frame(answered);
                ot3::threads::stm32_sends(frame.data(), static_cast<std::uint32_t>(frame.size()));
            }
            wait_ms(2);
        }
    });
    helpers.start([&] {  // the display
        while (running) {
            if (const auto lines = stm.lines().take_within(0); lines && !stm.answer_is_due()) {
                wait_ms(3);
            }
            wait_ms(11);
        }
    });
    while (ot3::threads::questions_to_stm32() < kEnoughQuestions) {
        wait_ms(100);
    }
    running = false;
    helpers.join();
    ot3::threads::stop_all();
    CHECK(work.in_order);
    CHECK(work.answers <= handed_over);
    CHECK(work.answers > 0);  // how many depends on the load of the computer: a full queue loses some
    MESSAGE("questions ", work.questions, ", answers handed over ", handed_over.load(), ", taken ", work.answers);
}

TEST_CASE("the lock against sleep is given back at the end, also if a frame begins while another one ends") {
    constexpr int kFrames = 30'000;
    ot3::board::StmLink stm({});
    stm.start();
    std::atomic<bool> sending = true;
    Helpers helpers;
    helpers.start([&] {
        const std::vector<std::uint8_t> frame = answer_frame(1);
        for (int i = 0; i < kFrames; ++i) {
            ot3::threads::stm32_sends(frame.data(), static_cast<std::uint32_t>(frame.size()));
        }
        sending = false;
    });
    std::array<std::uint8_t, 256> buffer{};
    while (sending) {
        static_cast<void>(stm.receive(buffer));
    }
    helpers.join();
    while (!stm.receive(buffer).empty()) {
    }
    wait_ms(5'000);  // far longer than the lock is held after the last frame
    static_cast<void>(stm.receive(buffer));
    CHECK(ot3::threads::awake_locks_held() == 0);
    CHECK_FALSE(ot3::threads::an_awake_lock_was_held_twice());
    ot3::threads::stop_all();
}

TEST_CASE("the log of the boiler's words takes every word at once while the main loop reads and empties it") {
    constexpr std::uint32_t kWords = 20'000;
    ot3::app::TrafficLog::Memory memory;
    ot3::app::TrafficLog log(memory);
    log.collect(true);
    std::atomic<std::uint32_t> taken = 0;  // the last word that the main loop has
    Helpers helpers;
    helpers.start([&] {
        for (std::uint32_t word = 1; word <= kWords; ++word) {
            while (word > taken + memory.kept.size()) {  // as many as fit wait at most, so none may be lost
                std::this_thread::yield();
            }
            log.add({.time_ms = word, .word = word, .from_boiler = word % 2 == 0});
        }
    });
    bool in_order = true;
    while (taken < kWords) {
        const auto waiting = log.waiting();
        std::uint32_t last = taken;
        for (const ot3::link::TrafficEntry& entry : waiting) {
            in_order = in_order && entry.word == last + 1 && entry.time_ms == entry.word;
            last = entry.word;
        }
        log.drop(waiting.size());
        taken = last;
    }
    helpers.join();
    CHECK(in_order);
    CHECK(log.waiting().empty());
    ot3::threads::stop_all();
}
