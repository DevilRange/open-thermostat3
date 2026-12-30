// A thermometer with the maker's firmware, which has to be read over a connection (spec 05b, 7.5). Packet and value are
// those of specs/vectors/05-ble.json.
#include <doctest/doctest.h>

#include <cstdint>

#include "bluetooth_bench.h"

namespace {

using ot3::control::RoomSource;
using ot3::device_test::Bench;
using ot3::device_test::kAddress;
using ot3::device_test::packet_with;
using ot3::device_test::run_bench;
using ot3::sim::Broadcast;
using ot3::sim::StockThermometer;
using Fault = StockThermometer::Fault;

const Broadcast kStockPacket{
    .address = {0xA4, 0xC1, 0x38, 0x12, 0x34, 0x56},
    .rssi_dbm = -60,
    .data = {0x02, 0x01, 0x06, 0x11, 0x16, 0x95, 0xFE, 0x50, 0x51, 0x52, 0x53,
             0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5A, 0x5B, 0x5C, 0x5D},
};

StockThermometer& thermometer(Bench& bench) {
    return bench.board.radio().link().thermometer();
}

/// A thermometer that measures 21.37 degrees and has just sent a packet.
void meet(Bench& bench, Fault fault = Fault::None) {
    thermometer(bench) = {.address = kStockPacket.address, .value = {0x59, 0x08, 0x2D, 0xAB, 0x0B}, .fault = fault};
    bench.pass();
    bench.hear(kStockPacket);
}

}  // namespace

TEST_CASE("connected mode: a read at once, then every two minutes, without listening and without a search") {
    const ot3::sim::Trace trace = run_bench([](Bench& bench) {
        meet(bench);
        CHECK_FALSE(bench.board.radio().is_scanning());
        CHECK(bench.board.radio().link().is_open());
        bench.run_for(1'000);
        CHECK(bench.reading().good);
        CHECK(bench.reading().value_c == doctest::Approx(21.37));
        CHECK(bench.part.thermometer().rssi_dbm() == -70);
        CHECK(bench.part.thermometer().values().battery_mv == 2'987);
        CHECK_FALSE(bench.board.radio().link().is_open());
        thermometer(bench).value[0] = 0x5A;
        bench.run_for(121'000);
        CHECK(bench.reading().value_c == doctest::Approx(21.38));
        bench.run_for(3 * 120'600);
        CHECK(bench.part.thermometer().statistics().received() == 5);
        CHECK(bench.part.thermometer().statistics().lost() == 0);
        CHECK_FALSE(bench.board.radio().is_scanning());
    });
    CHECK(trace.count("ble_gap_connect") == 5);
    CHECK(trace.count("ble_gattc_disc_svc_by_uuid") == 1);  // the handle stays known
    CHECK(trace.count("ble_gattc_disc_chrs_by_uuid") == 1);
    CHECK(trace.count("ble_gattc_read") == 5);
    CHECK(trace.count("ble_gap_terminate") == 5);
    CHECK(trace.count("ble_gap_disc") == 1);
}

TEST_CASE("connected mode: whatever fails, the connection is closed, the read repeated and the rest goes on") {
    for (const Fault fault :
         {Fault::OutOfReach, Fault::NotReported, Fault::LostBeforeService, Fault::NoService, Fault::NoCharacteristic,
          Fault::RefusesRead, Fault::LostDuringRead, Fault::SilentToRead, Fault::Silent}) {
        CAPTURE(static_cast<int>(fault));
        run_bench([fault](Bench& bench) {
            meet(bench, fault);
            bench.run_for(60'000);
            CHECK_FALSE(bench.reading().ready);
            CHECK(bench.part.thermometer().statistics().lost() >= 4);
            thermometer(bench).fault = Fault::None;
            bench.run_for(21'000);
            CHECK(bench.reading().good);
            bench.run_for(500);
            CHECK_FALSE(bench.board.radio().link().is_open());
        });
    }
}

TEST_CASE("connected mode: a value that is too short is a failed read, a longer one is taken") {
    run_bench([](Bench& bench) {
        meet(bench);
        thermometer(bench).value = {0x59, 0x08, 0x2D, 0xAB};
        bench.run_for(10'000);
        CHECK_FALSE(bench.reading().ready);
        thermometer(bench).value = {0x59, 0x08, 0x2D, 0xAB, 0x0B};
        thermometer(bench).value.resize(100);
        bench.run_for(5'000);
        CHECK(bench.reading().value_c == doctest::Approx(21.37));
    });
}

TEST_CASE("connected mode: a thermometer that goes out of reach has failed after 240 s and comes back by itself") {
    run_bench([](Bench& bench) {
        meet(bench);
        bench.run_for(1'000);
        thermometer(bench).fault = Fault::OutOfReach;
        bench.run_for(238'000);
        CHECK(bench.reading().good);
        bench.run_for(3'000);
        CHECK(bench.has_failed());
        bench.run_for(1'000'000);
        CHECK(bench.has_failed());
        const auto age_s = [&bench] { return bench.part.age_ms(ot3::board::now_ms()).value_or(0) / 1'000; };
        CHECK(age_s() >= 1'241);  // since the last value, not since the last attempt
        CHECK(age_s() <= 1'243);
        thermometer(bench).fault = Fault::None;
        bench.run_for(20'000);
        CHECK(bench.reading().good);
        CHECK(age_s() <= 20);
    });
}

TEST_CASE("connected mode: a link that breaks or a radio that stops answering in the middle of a read") {
    for (const std::uint32_t after_ms : {60U, 110U, 170U}) {
        for (const bool whole_radio : {false, true}) {
            CAPTURE(after_ms);
            run_bench([=](Bench& bench) {
                meet(bench);
                bench.run_for(after_ms);
                if (whole_radio) {
                    bench.board.radio().set_answering(false);
                    bench.run_for(3'000);
                    bench.board.radio().set_answering(true);
                } else {
                    bench.board.radio().link().drop();
                }
                bench.run_for(20'000);
                CHECK(bench.reading().good);
                bench.run_for(500);
                CHECK_FALSE(bench.board.radio().link().is_open());
            });
        }
    }
}

enum class Action : std::uint8_t { Search, Source, Address };

/// Does this in the middle of a read of a thermometer with this fault.
void interrupt(Bench& bench, Action action, Fault fault, std::uint32_t after_ms) {
    CAPTURE(static_cast<int>(action));
    CAPTURE(static_cast<int>(fault));
    CAPTURE(after_ms);
    meet(bench, fault);
    bench.run_for(after_ms);
    if (action == Action::Search) {
        CHECK(bench.part.start_search(ot3::board::now_ms()));
    }
    bench.source = action == Action::Source ? RoomSource::Builtin : RoomSource::Ble;
    bench.address = action == Action::Address ? "a4:c1:38:12:34:57" : kAddress;
    bench.run_for(1'500);
    CHECK_FALSE(bench.board.radio().link().is_open());
    CHECK_FALSE(bench.board.radio().link().is_connecting());
    CHECK(bench.board.radio().is_scanning() == (action != Action::Source));
    if (action != Action::Search) {
        return;
    }
    thermometer(bench).fault = Fault::None;
    bench.hear(kStockPacket);  // does not start it again meanwhile
    CHECK(bench.part.found().size() == 1);
    CHECK(bench.part.found()[0].is_connectable);
    bench.run_for(31'000);
    CHECK_FALSE(bench.part.is_searching());
    bench.hear(kStockPacket);
    bench.run_for(500);
    CHECK(bench.reading().good);
}

TEST_CASE("connected mode: the search of the user, another source and another address end it in every step") {
    for (const Action action : {Action::Search, Action::Source, Action::Address}) {
        for (const Fault fault : {Fault::None, Fault::OutOfReach, Fault::LateConnection, Fault::Silent}) {
            for (const std::uint32_t after_ms : {0U, 60U, 110U, 170U, 220U, 400U}) {
                run_bench([=](Bench& bench) { interrupt(bench, action, fault, after_ms); });
            }
        }
    }
}

TEST_CASE("connected mode: while the radio does not answer no read begins, so none is lost") {
    run_bench([](Bench& bench) {
        meet(bench);
        bench.run_for(60'000);
        bench.board.radio().set_answering(false);
        bench.run_for(100'000);  // the next read is due after 120 s
        CHECK(bench.part.thermometer().statistics().lost() == 0);
        CHECK(bench.part.thermometer().statistics().received() == 1);
        bench.board.radio().set_answering(true);
        bench.run_for(1'000);
        CHECK(bench.part.thermometer().statistics().received() == 2);
    });
}

TEST_CASE("connected mode: of a thermometer that has another firmware now, nothing is heard until it is chosen again") {
    run_bench([](Bench& bench) {  // as the original
        meet(bench);
        bench.run_for(1'000);
        bench.hear(packet_with(1'900, 5));
        CHECK(bench.reading().value_c == doctest::Approx(21.37));
        bench.source = RoomSource::Builtin;
        bench.pass();
        bench.source = RoomSource::Ble;
        bench.pass();
        bench.hear(packet_with(1'900, 6));
        CHECK(bench.reading().value_c == 19.0F);
    });
}
