#include "ot3/hybrid_low_power.h"

#include <doctest/doctest.h>

#include "hybrid_fixes.h"

namespace {

using namespace ot3::hybrid;
using ot3::test::kHybridOriginal;

struct Calibration {
    explicit Calibration(const HybridDeviations& deviations = kHybridOriginal) : low_power(deviations) {
        input.now_ms = 1000;
        input.flow_c = 45.0F;
        input.modulation_percent = 20.0F;
        input.flame = true;
        CHECK(low_power.start_calibration(input, false, limit));
    }
    CalibrationStep run(int seconds) {
        CalibrationStep step = CalibrationStep::NotRunning;
        for (int i = 0; i < seconds; ++i) {
            input.now_ms += 1000;
            step = low_power.step_calibration(input, limit);
        }
        return step;
    }
    LowPower low_power;
    CalibrationInput input{};
    ModulationLimit limit{85, false};
};

TEST_CASE("hybrid calibration: finds a steady flow temperature and gives the limit back") {
    Calibration calibration;
    CHECK(calibration.low_power.calibrating());
    CHECK(calibration.limit.max_percent == 0);
    CHECK(calibration.limit.always_sent);
    // It looks from second 241 on, for more than 180 s.
    CHECK(calibration.run(421) == CalibrationStep::Running);
    CHECK(calibration.run(1) == CalibrationStep::Found);
    CHECK(calibration.low_power.lowest_flow_c() == 45.0F);
    CHECK_FALSE(calibration.low_power.calibrating());
    CHECK(calibration.limit.max_percent == 85);
    CHECK_FALSE(calibration.limit.always_sent);
    CHECK(calibration.run(1) == CalibrationStep::NotRunning);
}

TEST_CASE("hybrid calibration: a change of 0.3 K starts the wait again, a pause of the flame does not") {
    Calibration calibration;
    calibration.run(400);
    calibration.input.flow_c = 45.4F;
    calibration.run(1);
    calibration.input.flame = false;
    calibration.run(50);
    calibration.input.flame = true;
    CHECK(calibration.run(181) == CalibrationStep::Running);
    CHECK(calibration.run(1) == CalibrationStep::Found);
    CHECK(calibration.low_power.lowest_flow_c() == 45.4F);
}

TEST_CASE("hybrid calibration: an implausible temperature is no result") {
    Calibration calibration;
    SUBCASE("too low") {
        calibration.input.flow_c = 30.0F;
    }
    SUBCASE("too high") {
        calibration.input.flow_c = 90.0F;
    }
    CHECK(calibration.run(422) == CalibrationStep::Running);
    CHECK(calibration.run(1) == CalibrationStep::Finished);
    CHECK_FALSE(known(calibration.low_power.lowest_flow_c()));
}

TEST_CASE("hybrid calibration: ends after 20 minutes, with the link, or when told to") {
    Calibration calibration;
    SUBCASE("time") {
        calibration.input.flame = false;
        CHECK(calibration.run(1200) == CalibrationStep::Running);
        CHECK(calibration.run(1) == CalibrationStep::Finished);
    }
    SUBCASE("link") {
        calibration.input.link_lost = true;
        CHECK(calibration.run(1) == CalibrationStep::Finished);
    }
    SUBCASE("cancelled") {
        calibration.low_power.cancel_calibration(calibration.limit);
        calibration.low_power.cancel_calibration(calibration.limit);
    }
    CHECK_FALSE(calibration.low_power.calibrating());
    CHECK(calibration.limit.max_percent == 85);
}

TEST_CASE("hybrid calibration: a boiler that ignores the limit") {
    Calibration calibration;
    calibration.input.modulation_percent = 71.0F;
    SUBCASE("for more than a minute") {
        CHECK(calibration.run(241) == CalibrationStep::Running);
        CHECK(calibration.run(1) == CalibrationStep::LimitIgnored);
        CHECK(calibration.limit.max_percent == 85);
    }
    SUBCASE("not if it follows in between") {
        calibration.run(230);
        calibration.input.modulation_percent = 70.0F;
        calibration.run(1);
        calibration.input.modulation_percent = 71.0F;
        CHECK(calibration.run(61) == CalibrationStep::Running);
        CHECK(calibration.run(1) == CalibrationStep::LimitIgnored);
    }
}

TEST_CASE("hybrid calibration: refused while running, without a link and without effect") {
    Calibration calibration;
    CHECK_FALSE(calibration.low_power.start_calibration(calibration.input, false, calibration.limit));
    calibration.low_power.cancel_calibration(calibration.limit);
    CHECK_FALSE(calibration.low_power.start_calibration(calibration.input, true, calibration.limit));
    calibration.input.link_lost = true;
    CHECK_FALSE(calibration.low_power.start_calibration(calibration.input, false, calibration.limit));
    CHECK(calibration.limit.max_percent == 85);
}

TEST_CASE("hybrid pulsing: a limit written while the modulation is held is lost") {
    LowPower low_power(kHybridOriginal);
    ModulationLimit limit{70, false};
    CHECK(low_power.hold_while_pulsing(true, limit));
    limit = {55, false};
    CHECK(low_power.hold_while_pulsing(true, limit));
    CHECK(limit.max_percent == 0);
    CHECK(limit.always_sent);
    CHECK_FALSE(low_power.hold_while_pulsing(false, limit));
    CHECK(limit.max_percent == 70);
}

TEST_CASE("hybrid pulsing: holds the modulation at 0 and hands over to the calibration") {
    LowPower low_power(kHybridOriginal);
    ModulationLimit limit{70, false};
    CHECK_FALSE(low_power.hold_while_pulsing(false, limit));
    CHECK(limit.max_percent == 70);
    CHECK(low_power.hold_while_pulsing(true, limit));
    CHECK(low_power.hold_while_pulsing(true, limit));
    CHECK(limit.max_percent == 0);
    CHECK(limit.always_sent);

    CHECK(low_power.start_calibration({}, false, limit));
    CHECK_FALSE(low_power.hold_while_pulsing(false, limit));
    CHECK(limit.max_percent == 0);  // the calibration still needs it
    low_power.cancel_calibration(limit);
    CHECK(limit.max_percent == 70);
    CHECK_FALSE(limit.always_sent);
}

}  // namespace
