// Settings and the check of a program in the flash never at the same time (F08, section 4).
#include <doctest/doctest.h>

#include <atomic>
#include <thread>

#include "ot3/update/quiet_flash.h"

namespace {

using ot3::update::QuietFlash;

TEST_CASE("quiet flash: one side waits, the other one comes back later") {
    QuietFlash flash;
    CHECK(flash.try_begin_writing());
    flash.ask();
    CHECK_FALSE(flash.is_quiet());  // the write that is under way is waited for
    flash.end_writing();
    CHECK(flash.is_quiet());
    CHECK_FALSE(flash.try_begin_writing());
    CHECK(flash.is_quiet());
    flash.release();
    CHECK(flash.try_begin_writing());
}

TEST_CASE("quiet flash: two tasks at once") {
    constexpr int kRounds = 20'000;
    QuietFlash flash;
    std::atomic<bool> is_checking = false;
    std::atomic<bool> is_over = false;
    std::atomic<int> collisions = 0;
    std::thread main_loop([&] {
        while (!is_over) {
            if (flash.try_begin_writing()) {
                collisions += is_checking ? 1 : 0;
                flash.end_writing();
            }
        }
    });
    for (int i = 0; i < kRounds; ++i) {
        flash.ask();
        while (!flash.is_quiet()) {
            std::this_thread::yield();
        }
        is_checking = true;
        is_checking = false;
        flash.release();
    }
    is_over = true;
    main_loop.join();
    CHECK(collisions == 0);
}

}  // namespace
