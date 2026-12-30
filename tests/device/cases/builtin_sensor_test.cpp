// The driver of the built-in sensor: a sensor that is missing or stuck must not hold up the main loop (F04).
#include <doctest/doctest.h>

#include <algorithm>
#include <functional>
#include <memory>

#include "builtin_sensor_driver.h"
#include "ot3/board/i2c_bus.h"
#include "ot3/board/time.h"
#include "sim/board.h"
#include "sim/kernel.h"
#include "sim/trace.h"

namespace {

using ot3::app::BuiltinSensorDriver;
using ot3::board::now_ms;
using ot3::board::wait_ms;
using ot3::sim::Board;

constexpr std::uint16_t kSensorAddress = 0x38;
constexpr std::uint32_t kTimeoutMs = 50;  // of one transfer

/// Not calibrated, and busy for this long after each command.
class SlowSensor final : public ot3::sim::I2cChip {
public:
    explicit SlowSensor(std::uint32_t busy_ms) : busy_ms_(busy_ms) {}
    ot3::sim::Bytes transfer(std::span<const std::uint8_t> written, std::size_t wanted) override {
        constexpr std::uint8_t kBusy = 0x80;
        constexpr std::uint8_t kCalibrated = 0x18;
        if (!written.empty()) {
            command_ms_ = now_ms();
            was_told_ = true;
        }
        ot3::sim::Bytes answer(wanted);
        if (!answer.empty() && was_told_) {
            answer[0] = now_ms() - command_ms_ < busy_ms_ ? kBusy : kCalibrated;
        }
        return answer;
    }

private:
    std::uint32_t busy_ms_;
    std::uint32_t command_ms_ = 0;
    bool was_told_ = false;
};

void run(const std::function<void(Board&, BuiltinSensorDriver&)>& body) {
    ot3::sim::Trace trace;
    ot3::sim::Kernel kernel(trace);
    Board board(kernel);
    bool finished = false;
    kernel.start_main([&] {
        ot3::board::I2cBus bus;
        BuiltinSensorDriver driver(bus);
        body(board, driver);
        finished = true;
        kernel.end_task();
    });
    kernel.run_until(120'000);
    CHECK(finished);
}

struct Round {
    bool works = false;             ///< what the core was told at its question
    std::uint32_t longest_ms = 0;   ///< that one call took
    std::uint32_t together_ms = 0;  ///< that all of them took
};

/// The core's question and then the main loop until the next one, 5 s later.
Round ask_and_work(BuiltinSensorDriver& driver) {
    constexpr std::uint32_t kPassMs = 10;
    constexpr std::uint32_t kPollMs = 5'000;
    Round round;
    const std::uint32_t start_ms = now_ms();
    const auto measure = [&](const std::function<void()>& call) {
        const std::uint32_t before_ms = now_ms();
        call();
        round.longest_ms = std::max(round.longest_ms, now_ms() - before_ms);
        round.together_ms += now_ms() - before_ms;
    };
    measure([&] { round.works = driver.initialise(); });
    while (now_ms() - start_ms < kPollMs) {
        wait_ms(kPassMs);
        measure([&] { driver.work(now_ms()); });
    }
    return round;
}

}  // namespace

TEST_CASE("a sensor that is there works after the first start") {
    run([](Board& board, BuiltinSensorDriver& driver) {
        board.connect_aht20();
        CHECK(driver.initialise());
        CHECK(now_ms() == 40);
    });
}

TEST_CASE("only the first start of a missing sensor waits; one that comes later is found by the next") {
    run([](Board& board, BuiltinSensorDriver& driver) {
        CHECK_FALSE(driver.initialise());
        CHECK(now_ms() == 20);
        for (int i = 0; i < 3; ++i) {
            const Round round = ask_and_work(driver);
            CHECK_FALSE(round.works);
            CHECK(round.longest_ms == 0);
        }
        board.connect_aht20();
        CHECK_FALSE(ask_and_work(driver).works);
        CHECK(ask_and_work(driver).works);
        CHECK(driver.start_measurement());
    });
}

TEST_CASE("a sensor that answers late is waited for between the passes") {
    run([](Board& board, BuiltinSensorDriver& driver) {
        CHECK_FALSE(driver.initialise());
        board.connect(kSensorAddress, std::make_unique<SlowSensor>(150));
        const Round start = ask_and_work(driver);
        CHECK_FALSE(start.works);
        CHECK(start.longest_ms == 0);
        CHECK(ask_and_work(driver).works);
    });
}

TEST_CASE("a sensor that stays busy for ever is given up and asked again") {
    run([](Board& board, BuiltinSensorDriver& driver) {
        CHECK_FALSE(driver.initialise());
        board.connect(kSensorAddress, std::make_unique<SlowSensor>(1'000'000));
        for (int i = 0; i < 3; ++i) {
            const Round round = ask_and_work(driver);
            CHECK_FALSE(round.works);
            CHECK(round.longest_ms == 0);
        }
        board.connect_aht20();
        CHECK_FALSE(ask_and_work(driver).works);
        CHECK(ask_and_work(driver).works);
    });
}

TEST_CASE("a bus that hangs costs a pass one time-out, and two in 5 s") {
    run([](Board& board, BuiltinSensorDriver& driver) {
        CHECK_FALSE(driver.initialise());
        board.hang_i2c(true);
        for (int i = 0; i < 3; ++i) {
            const Round round = ask_and_work(driver);
            CHECK_FALSE(round.works);
            CHECK(round.longest_ms == kTimeoutMs);
            CHECK(round.together_ms == 2 * kTimeoutMs);
        }
    });
}

TEST_CASE("a bus that hangs at any moment of a repeated start costs a pass one time-out") {
    for (std::uint32_t hangs_after_ms = 0; hangs_after_ms <= 300; hangs_after_ms += 10) {
        CAPTURE(hangs_after_ms);
        run([&](Board& board, BuiltinSensorDriver& driver) {
            CHECK_FALSE(driver.initialise());
            board.connect(kSensorAddress, std::make_unique<SlowSensor>(150));
            CHECK_FALSE(driver.initialise());
            std::uint32_t longest_ms = 0;
            for (std::uint32_t pass = 0; pass < 100; ++pass) {
                wait_ms(10);
                board.hang_i2c(pass * 10 >= hangs_after_ms);
                const std::uint32_t before_ms = now_ms();
                driver.work(before_ms);
                longest_ms = std::max(longest_ms, now_ms() - before_ms);
            }
            CHECK(longest_ms <= kTimeoutMs);
            board.hang_i2c(false);
            board.connect_aht20();
            static_cast<void>(ask_and_work(driver));
            CHECK(ask_and_work(driver).works);
        });
    }
}

TEST_CASE("a sensor that dies while it measures costs a pass one time-out") {
    run([](Board& board, BuiltinSensorDriver& driver) {
        board.connect_aht20();
        REQUIRE(driver.initialise());
        board.hang_i2c(true);
        const std::uint32_t before_ms = now_ms();
        CHECK_FALSE(driver.start_measurement());
        CHECK(now_ms() - before_ms == kTimeoutMs);
        CHECK(driver.read_measurement().status == ot3::control::RawMeasurement::Status::Failed);
        CHECK(now_ms() - before_ms == 2 * kTimeoutMs);
    });
}
