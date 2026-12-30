// F09 from the command to what Home Assistant shows: commands, schedule with hold, and session together.
#include <doctest/doctest.h>

#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "json.h"
#include "memory_storage.h"
#include "mqtt_fixes.h"
#include "mqtt_session_bench.h"
#include "ot3/room_schedule.h"

namespace {

using namespace ot3;
using ot3::test::SessionBench;
using settings::Id;
using settings::Refusal;

constexpr std::int64_t kMonday = 1767571200;  // 2026-01-05 00:00 UTC
constexpr std::int64_t kMinute = 60;
constexpr std::int64_t kHour = 3600;

/// A thermostat with Home Assistant, all corrections on, mode heat, 20 degrees wanted, no schedule.
class Home {
public:
    Home() {
        REQUIRE(settings().set(Id::ChMode, "heat"));
        REQUIRE(settings().set(Id::Tz, "UTC0"));
        settings().set<Id::RoomSp>(20.0F);
        settings().set<Id::OptStart>(false);
        restart();
    }

    /// Starts the schedule and the hold as they were stored, and connects.
    void restart() {
        schedule_.emplace(settings(), schedule::PlanStorage(storage_, {settings_storage_, ours_}),
                          schedule::ScheduleDeviations{});
        bench.session = mqtt::Session(bench.id, {.name = "a", .url = "b", .version = "c"}, {}, {});
        connect();
        run(1);
    }
    void connect() { bench.session.connected(settings(), bench.broker); }

    void run(std::int64_t seconds) {
        for (std::int64_t i = 0; i < seconds; ++i) {
            ++clock_s;
            schedule_->pass(settings(), {.now_ms = bench.now_ms,
                                         .unix_s = clock_s,
                                         .room_c = 19.0F,
                                         .room_known = true,
                                         .on_fallback = false,
                                         .is_corrected = false,
                                         .outside_c = NAN});
            const schedule::Hold& hold = schedule_->hold();
            bench.live.hold = {.mode = hold.mode(), .temperature_c = hold.temperature_c(), .until_s = hold.until_s()};
            (void)bench.pass(1000);
            if (bench.state() == 1) {
                state = json::parse(bench.payload("/stat/things/thermostat/properties"));
            }
        }
    }

    /// Does what the thermostat does with a message, and then one pass. Returns why it was refused.
    Refusal send(std::string_view command, std::string_view payload, bool retained = false) {
        const Refusal refusal = send_with(schedule_->hold().mode(), command, payload, retained);
        run(1);
        return refusal;
    }
    /// The same without the pass, for a caller who says that `running` is the hold of now.
    Refusal send_with(schedule::HoldMode running, std::string_view command, std::string_view payload,
                      bool retained = false) {
        using Kind = mqtt::Order::Kind;
        const mqtt::Topic topic = mqtt::Topics(bench.id, true).command(command);
        const mqtt::Recipient recipient{.id = bench.id, .hold = running};
        const mqtt::Order order = mqtt::take_message(settings(), recipient, {topic.view(), payload, retained}, {}, {});
        if (order.kind == Kind::RoomSetpoint) {
            schedule_->set_setpoint(order.temperature_c, settings(), clock_s);
        }
        const bool ends_boost = order.kind == Kind::EndBoost && schedule_->hold().mode() == schedule::HoldMode::Boost;
        return order.kind == Kind::Hold || ends_boost ? ask(order.hold) : order.refusal;
    }
    /// The request as the web page sends it.
    Refusal send_from_page(std::string_view body) {
        const Refusal refusal = ask(schedule::read_hold_request(body, {}).request);
        run(1);
        return refusal;
    }

    [[nodiscard]] settings::Settings& settings() { return bench.settings; }
    [[nodiscard]] float target_c() { return settings().get<Id::RoomSp>(); }
    /// What Home Assistant knows.
    [[nodiscard]] std::string shown() const { return state["holdMode"].text(); }
    [[nodiscard]] std::int64_t shown_end_s() const { return static_cast<std::int64_t>(state["holdUntil"].number()); }

    SessionBench bench{mqtt::MqttDeviations{}, Deviations{}};
    std::int64_t clock_s = kMonday + (12 * kHour);
    json::Value state;  ///< the last message

private:
    [[nodiscard]] Refusal ask(const schedule::HoldRequest& wanted) {
        return schedule_->request(wanted, settings(), clock_s);
    }

    test::MemoryStorage storage_;
    test::MemoryStorage ours_;
    test::MemoryStorage settings_storage_;
    std::optional<schedule::RoomSchedule> schedule_;
};

TEST_CASE("the switch starts a boost, Home Assistant sees it at once, and it ends by itself") {
    Home home;
    CHECK(home.shown() == "off");
    const std::int64_t start_s = home.clock_s;
    CHECK(home.send("boost", "on") == Refusal::None);
    CHECK(home.target_c() == 22.0F);
    CHECK(home.shown() == "boost");
    CHECK(home.state["holdSetpoint"].number() == 22);
    CHECK(home.shown_end_s() == start_s + kHour);
    home.run(58 * kMinute);
    CHECK(home.shown() == "boost");
    home.run(2 * kMinute);
    CHECK(home.shown() == "off");
    CHECK(home.target_c() == 20.0F);
}

TEST_CASE("an automation that asks for a boost every minute does not put off its end") {
    for (const std::string_view command : {"boost", "preset", "hold"}) {
        INFO(command);
        const std::string_view payload = command == "boost"    ? "on"
                                         : command == "preset" ? "boost"
                                                               : R"({"mode":"boost"})";
        Home home;
        (void)home.send(command, payload);
        const std::int64_t end_s = home.shown_end_s();
        for (int minute = 1; minute < 60; ++minute) {
            home.run(kMinute - 1);
            (void)home.send(command, payload);
            REQUIRE(home.shown_end_s() == end_s);
        }
        home.run(kMinute);
        CHECK(home.shown() == "off");
    }
}

TEST_CASE("everything that ends a boost also ends it in Home Assistant") {
    struct End {
        const char* command;
        const char* payload;
        float target_c;
    };
    for (const End& end : {End{"boost", "off", 20.0F}, End{"preset", "none", 20.0F},
                           End{"hold", R"({"mode":"off"})", 20.0F}, End{"targetTemperature", "18.5", 18.5F}}) {
        INFO(end.command);
        Home home;
        (void)home.send("preset", "boost");
        REQUIRE(home.shown() == "boost");
        CHECK(home.send(end.command, end.payload) == Refusal::None);
        CHECK(home.shown() == "off");
        CHECK(home.target_c() == end.target_c);
    }
    Home home;
    (void)home.send("boost", "on");
    CHECK(home.send_from_page(R"({"mode":"off"})") == Refusal::None);
    CHECK(home.shown() == "off");
    CHECK(home.target_c() == 20.0F);
}

TEST_CASE("an end is not lost if the caller still says what ran before the last commands") {
    struct Way {
        const char* command;
        const char* start;
        const char* end;
    };
    const Way by_switch{"boost", "on", "off"};
    const Way by_preset{"preset", "boost", "none"};
    const Way by_values{"hold", R"({"mode":"boost"})", R"({"mode":"off"})"};
    constexpr schedule::HoldMode kBefore = schedule::HoldMode::Off;
    for (const Way& start : {by_switch, by_preset, by_values}) {
        for (const Way& end : {by_switch, by_preset, by_values}) {
            INFO(start.command, " ", end.command);
            Home home;
            CHECK(home.send_with(kBefore, start.command, start.start) == Refusal::None);
            CHECK(home.target_c() == 22.0F);
            CHECK(home.send_with(kBefore, end.command, end.end) == Refusal::None);
            CHECK(home.target_c() == 20.0F);
        }
    }
    // As it was found: on, none, off, one right after the other.
    Home home;
    (void)home.send_with(kBefore, "boost", "on");
    (void)home.send_with(kBefore, "preset", "none");
    (void)home.send_with(kBefore, "boost", "off");
    home.run(1);
    CHECK(home.shown() == "off");
    CHECK(home.target_c() == 20.0F);
    // The switch leaves away alone, also if the caller still says that a boost is running.
    (void)home.send_with(kBefore, "preset", "away");
    (void)home.send_with(schedule::HoldMode::Boost, "boost", "off");
    home.run(1);
    CHECK(home.shown() == "away");
}

TEST_CASE("page and Home Assistant see the same hold, whoever started it") {
    Home home;
    (void)home.send_from_page(R"({"mode":"boost","temp":23,"minutes":30})");
    CHECK(home.shown() == "boost");
    const std::int64_t end_s = home.shown_end_s();
    (void)home.send("boost", "on");
    (void)home.send("preset", "boost");
    CHECK(home.target_c() == 23.0F);
    CHECK(home.shown_end_s() == end_s);

    (void)home.send("preset", "away");
    CHECK(home.shown() == "away");
    CHECK(home.target_c() == 16.0F);
    CHECK(home.state["holdUntil"].is_null());
    (void)home.send("boost", "off");  // of the switch, which is off already
    CHECK(home.shown() == "away");
    (void)home.send("preset", "none");
    CHECK(home.target_c() == 20.0F);
}

TEST_CASE("each preset sets the target that the page's button sets") {
    Home home;
    (void)home.send("preset", "away");
    CHECK(home.target_c() == 16.0F);
    (void)home.send("preset", "vacation");
    CHECK(home.target_c() == 10.0F);
    CHECK(home.state["holdSetpoint"].number() == 10);
    CHECK(home.state["holdUntil"].is_null());
    (void)home.send("preset", "none");
    CHECK(home.target_c() == 20.0F);
    (void)home.send("hold", R"({"mode":"vacation"})");  // as `/hold` without a temperature
    CHECK(home.target_c() == home.settings().get<Id::FrostTemp>());
}

TEST_CASE("a command with values of its own, numbers also as text (decision 54)") {
    Home home;
    const std::int64_t start_s = home.clock_s;
    CHECK(home.send("hold", R"({"mode":"boost","temp":"23","minutes":"45"})") == Refusal::None);
    CHECK(home.target_c() == 23.0F);
    CHECK(home.shown_end_s() == start_s + (45 * kMinute));
    CHECK(home.send("hold", R"({"mode":"boost","temp":"warm"})") != Refusal::None);
    CHECK(home.send("hold", R"({"mode":"boost","minutes":-5})") != Refusal::None);
    CHECK(home.target_c() == 23.0F);
    home.run(kMinute);
    const std::int64_t again_s = home.clock_s;
    CHECK(home.send("hold", R"({"mode":"boost","temp":23,"minutes":45})") == Refusal::None);
    CHECK(home.shown_end_s() == again_s + (45 * kMinute));
}

TEST_CASE("in the mode cool there is no hold, and Home Assistant never sees one") {
    Home home;
    REQUIRE(home.settings().set(Id::ChMode, "cool"));
    CHECK(home.send("boost", "on") == Refusal::NoHold);
    CHECK(home.shown() == "off");
    CHECK(home.send("preset", "away") == Refusal::NoHold);
    CHECK(home.shown() == "off");
    CHECK(home.target_c() == 20.0F);
}

TEST_CASE("the broker is lost during a boost") {
    Home home;
    (void)home.send("boost", "on");
    home.bench.session.disconnected();
    home.run(10 * kMinute);
    home.connect();
    // What an automation had sent with the retain flag comes again with every connection.
    (void)home.send("preset", "none", true);
    CHECK(home.shown() == "boost");
    home.bench.session.disconnected();
    home.run(kHour);
    CHECK(home.shown() == "boost");  // the last that was heard
    home.connect();
    (void)home.send("boost", "on", true);
    CHECK(home.shown() == "off");
    CHECK(home.target_c() == 20.0F);
}

TEST_CASE("a boost goes on after a restart, and Home Assistant is told") {
    Home home;
    (void)home.send("boost", "on");
    const std::int64_t end_s = home.shown_end_s();
    home.state = json::parse("{}");
    home.restart();
    CHECK(home.shown() == "boost");
    CHECK(home.shown_end_s() == end_s);
}

TEST_CASE("a schedule point during the boost counts when it ends") {
    Home home;
    REQUIRE(home.settings().set(Id::Schedule, R"({"mo":[{"t":"00:00","v":20},{"t":"12:30","v":18}]})"));
    home.settings().set<Id::ScheduleEn>(true);
    home.run(5);
    (void)home.send("boost", "on");
    home.run(45 * kMinute);
    CHECK(home.shown() == "boost");
    CHECK(home.target_c() == 22.0F);
    (void)home.send("boost", "off");
    CHECK(home.shown() == "off");
    CHECK(home.target_c() == 18.0F);
}

}  // namespace
