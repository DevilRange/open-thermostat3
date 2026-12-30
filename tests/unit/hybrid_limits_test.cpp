#include <doctest/doctest.h>

#include "hybrid_bench.h"
#include "nothing_known.h"
#include "ot3/hybrid_burn.h"
#include "ot3/hybrid_condensing.h"
#include "ot3/hybrid_defrost.h"
#include "ot3/hybrid_pulse.h"
#include "ot3/hybrid_statistics.h"
#include "ot3/hybrid_window.h"

// Exactly at a limit: the places where "more than" and "at least" differ.

namespace {

using namespace ot3::hybrid;
using doctest::Approx;
using ot3::test::GovernorBench;

Pass at(std::uint32_t now_ms) {
    Pass pass = ot3::test::kNoPass;
    pass.in.now_ms = now_ms;
    pass.in.heating_enabled = true;
    pass.in.boiler.ch_active = true;
    pass.dt_s = 1.0F;
    return pass;
}

TEST_CASE("hybrid limits: a window needs a drop of 0.1 K, and 120 s between two values are not too long") {
    WindowDetector window(ot3::test::kHybridOriginal);
    const auto see = [&window](std::uint32_t second, float room_c) {
        Pass pass = at(second * 1000);
        pass.in.room_c = room_c;
        window.step(pass, Settings{});
        return window.open(pass.in.now_ms);
    };
    SUBCASE("0.1 K, all within the time") {
        CHECK_FALSE(see(1, 0.1F));
        CHECK_FALSE(see(41, 0.06F));
        CHECK_FALSE(see(81, 0.03F));
        CHECK(see(121, 0.0F));
    }
    SUBCASE("120 s") {
        CHECK_FALSE(see(1, 1.0F));
        CHECK_FALSE(see(121, 0.9F));
        CHECK_FALSE(see(241, 0.8F));
        CHECK(see(361, 0.7F));
    }
}

TEST_CASE("hybrid limits: starts are counted for exactly one hour") {
    BurnTracker burns(ot3::test::kHybridOriginal);
    Pass pass = at(1000);
    pass.ch_burning = true;
    CHECK(burns.step(pass, 45.0F, 45.0F));
    pass.in.now_ms = 1000 + 3'599'999;
    CHECK_FALSE(burns.step(pass, 45.0F, 45.0F));
    CHECK(burns.starts_this_hour() == 1);
    pass.in.now_ms = 1000 + 3'600'000;
    CHECK_FALSE(burns.step(pass, 45.0F, 45.0F));
    CHECK(burns.starts_this_hour() == 0);
}

TEST_CASE("hybrid limits: a short burn is news for less than 2 seconds") {
    BurnTracker burns(ot3::test::kHybridOriginal);
    Pass pass = at(1000);
    pass.ch_burning = true;
    CHECK(burns.step(pass, 45.0F, 45.0F));
    pass.in.now_ms = 41'000;
    pass.ch_burning = false;
    CHECK_FALSE(burns.step(pass, 45.0F, 45.0F));
    CHECK(burns.short_burn_just_ended(42'999, 180));
    CHECK_FALSE(burns.short_burn_just_ended(43'000, 180));
    CHECK_FALSE(burns.short_burn_just_ended(42'000, 40));
}

TEST_CASE("hybrid limits: a load of exactly 90 % does not end the pulsing") {
    LowLoadPulse pulse;
    const Settings settings;
    CHECK(pulse.step(State::PulseOff, {1000, 0.9F, false, 6}, settings).state == State::PulseOff);
    CHECK(pulse.step(State::PulseOff, {901'000, 0.9F, false, 6}, settings).state == State::PulseOff);
    CHECK(pulse.step(State::PulseOff, {902'000, 0.91F, false, 6}, settings).state == State::PulseOff);
    const Transition end = pulse.step(State::PulseOff, {1'502'001, 0.91F, false, 6}, settings);
    CHECK(end.state == State::Demand);
    CHECK(end.duty_percent == Approx(91.0));  // still shown in this call
}

TEST_CASE("hybrid limits: the condensing guard") {
    CondensingGuard guard;
    CondensingInput input{300'000, 45.0F, 0.0F, 53.0F, 52.0F};
    CHECK(guard.limit(input) == 44.5F);
    SUBCASE("a room error of exactly 0.3 K is too much") {
        input.now_ms += 300'000;
        input.error_k = 0.3F;
        CHECK(guard.limit(input) == 44.5F);
        input.error_k = 0.29F;
        CHECK(guard.limit(input) == 44.0F);
    }
    SUBCASE("a demand below the limit removes it with the next step, not at once") {
        input.return_mean_c = 40.0F;
        input.demand_c = 40.0F;
        input.now_ms += 299'999;
        CHECK(guard.limit(input) == 44.5F);
        input.now_ms += 1;
        CHECK_FALSE(known(guard.limit(input)));
    }
    SUBCASE("a return exactly 1 K below the target does not raise it") {
        input.return_mean_c = 51.0F;
        input.now_ms += 300'000;
        CHECK(guard.limit(input) == 44.5F);
    }
}

TEST_CASE("hybrid limits: the reference for defrosting is 3 minutes old at most") {
    DefrostDetector defrost;
    defrost.watch(1000, 45.0F, true);
    SUBCASE("exactly 3 minutes") {
        defrost.watch(181'000, 39.9F, true);
        CHECK(defrost.active(181'000));
    }
    SUBCASE("longer") {
        defrost.watch(181'001, 39.9F, true);
        CHECK_FALSE(defrost.active(181'001));
    }
    SUBCASE("a drop of exactly 5 K is none") {
        defrost.watch(2000, 40.0F, true);
        CHECK_FALSE(defrost.active(2000));
    }
}

TEST_CASE("hybrid limits: the gentle ramp ends with the 48th hour") {
    GovernorBench bench;
    bench.governor.set_demand_hours(47.0F);
    bench.settings.ch_max_c = 120.0F;
    bench.demand_c = 110.0F;
    bench.pass.dt_s = 3600.0F;                   // one hour at once, only to hit 48.0
    CHECK(bench.run().flow_c == Approx(110.0));  // 30 + 90, and not 30 + 60
}

TEST_CASE("hybrid limits: the pause ends with exactly the degree-minutes asked for") {
    GovernorBench bench;
    bench.settings.min_off_s = 0;
    bench.settings.release_degree_minutes = 1.0F;
    bench.pass.in.boiler.flow_c = 30.0F;  // 15 K below the demand: 0.25 K min per second
    bench.run();
    CHECK(bench.burn(40).state == State::OffLock);
    CHECK(bench.last.degree_minutes == -0.25F);
    CHECK(bench.run(2).state == State::OffLock);
    CHECK(bench.run().state == State::Demand);
    CHECK(bench.last.degree_minutes == -1.0F);
}

TEST_CASE("hybrid limits: burn minutes carry their rest over") {
    Statistics statistics(ot3::test::kHybridOriginal);
    Pass pass = at(1000);
    pass.ch_burning = true;
    pass.dt_s = 7.0F;
    for (int i = 0; i < 86; ++i) {  // 602 s
        statistics.step(pass);
    }
    CHECK(statistics.burn_minutes() == 10);
}

}  // namespace
