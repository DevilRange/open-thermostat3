// What a message from the broker does to the application.
#include <doctest/doctest.h>

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "commands.h"
#include "mqtt_house.h"

namespace {

using namespace ot3::network;
using ot3::schedule::HoldMode;
using ot3::settings::Id;
using ot3::test::has;
using ot3::test::take_notes;
using Lines = std::vector<std::string>;

constexpr Retained kFresh(false);

/// The hash of a text is its sum: enough to see that it is the right text.
class SumCrypto final : public Crypto {
public:
    explicit SumCrypto(const ot3::test::MqttHouse& house) : house_(&house) {}

    void fill_with_random(std::span<std::uint8_t> target) override {
        for (std::uint8_t& byte : target) {
            byte = 0xAB;
        }
    }
    void start_hash() override { sum_ = 0; }
    void add_to_hash(std::span<const std::uint8_t> piece) override {
        was_in_job = was_in_job || house_->in_job;
        for (const std::uint8_t byte : piece) {
            sum_ = static_cast<std::uint8_t>(sum_ + byte);
        }
    }
    [[nodiscard]] Digest finish_hash() override {
        Digest digest{};
        digest.fill(sum_);
        return digest;
    }
    bool was_in_job = false;

private:
    const ot3::test::MqttHouse* house_;
    std::uint8_t sum_ = 0;
};

const ot3::mqtt::DeviceId kId(ot3::mqtt::MacAddress{1, 2, 3, 4, 5, 6});

struct Bench {
    Bench() {
        house.values.set<Id::MqttIdTopics>(true);
        static_cast<void>(take_notes());
    }
    [[nodiscard]] static std::string topic_of(const std::string& command, bool with_id = true) {
        return std::string(ot3::mqtt::Topics(kId, with_id).command(command).view());
    }
    void send(const std::string& command, std::string_view payload, bool retained = false) {
        send_to(topic_of(command), payload, retained);
    }
    void send_to(std::string_view topic, std::string_view payload, bool retained = false) {
        commands.take({.topic = topic, .payload = payload, .total = payload.size(), .retained = Retained(retained)});
    }

    ot3::test::MqttHouse house;
    SumCrypto crypto{house};
    std::vector<char> memory = std::vector<char>(ot3::mqtt::kLongestIncoming);
    Commands commands{house, crypto, kId, memory};
};

TEST_CASE("a command changes its setting; another topic changes nothing") {
    Bench bench;
    bench.send("max_modulation", "55");
    CHECK(bench.house.values.get<Id::ModLevel>() == 55);
    bench.send_to(Bench::topic_of("max_modulation", false), "44");
    bench.send_to("other", "44");
    CHECK(bench.house.values.get<Id::ModLevel>() == 55);
    CHECK(bench.house.done.empty());
    CHECK(take_notes().empty());
}

TEST_CASE("what is no setting goes to the application") {
    Bench bench;
    bench.send("btnDisplayOn", "PRESS");
    bench.send("btnDisplayDimOn", "PRESS");
    bench.send("btnDisplayOff", "PRESS");
    bench.send("targetTemperature", "21.5");
    bench.send_to("diyless_thermostat_010203040506/iterm", "12.5000;1700000000", true);
    CHECK(bench.house.done ==
          Lines{"display 0", "display 1", "display 2", "room 21.500000", "integral 12.5000;1700000000"});
}

TEST_CASE("received temperatures go to the sensors") {
    constexpr std::uint32_t kSoonMs = 1500;  // after the pass in which the house takes the message
    Bench bench;
    ot3::control::PushedTemperature& room = bench.house.sensor_pass().pushed_room();
    ot3::control::PushedTemperature& outside = bench.house.sensor_pass().pushed_outside();
    room.enable(true);
    outside.enable(true);
    bench.send("temperature", "19.5");
    CHECK(room.reading(kSoonMs).value_c == 19.5F);
    CHECK_FALSE(outside.reading(kSoonMs).value_c == 19.5F);
    bench.send("outside_temperature", "-3.5");
    CHECK(room.reading(kSoonMs).value_c == 19.5F);
    CHECK(outside.reading(kSoonMs).value_c == -3.5F);
}

TEST_CASE("a temperature that jumps is dropped once with a line in the log; one for a source not in use without one") {
    for (const char* const command : {"temperature", "outside_temperature"}) {
        INFO(command);
        Bench bench;
        auto& sensors = bench.house.sensor_pass();
        auto& used = std::string_view(command) == "temperature" ? sensors.pushed_room() : sensors.pushed_outside();
        bench.send(command, "35");
        CHECK(take_notes().empty());  // no source
        used.enable(true);
        bench.send(command, "20");
        CHECK(take_notes().empty());
        bench.send(command, "35");
        CHECK(take_notes() ==
              Lines{"more than 10 K from the last value; dropped, the next one counts: " + std::string(command)});
        bench.send(command, "35.5");
        CHECK(take_notes().empty());
        CHECK(used.reading(1500).value_c == 35.5F);
    }
}

TEST_CASE("a number that cannot be used changes nothing and gives one line in the log") {
    struct Row {
        const char* command;
        const char* good;
        const char* bad;
    };
    for (const Row& row :
         {Row{"temperature", "20.5", "unknown"}, Row{"outside_temperature", "-3", "unavailable"},
          Row{"targetTemperature", "21", "warm"}, Row{"targetTemperature_manual", "45", ""},
          Row{"DHWSetpoint", "45", "1e38"}, Row{"max_modulation", "60", "101"}, Row{"max_modulation", "60", "x"}}) {
        INFO(row.command);
        Bench bench;
        bench.send(row.command, row.good);
        CHECK(take_notes().empty());
        const std::uint32_t revision = bench.house.values.revision();
        const std::size_t done = bench.house.done.size();
        bench.send(row.command, row.bad);
        CHECK(take_notes() == Lines{"not a number, or not an allowed one: " + std::string(row.command)});
        CHECK(bench.house.values.revision() == revision);
        CHECK(bench.house.done.size() == done);
    }
}

TEST_CASE("Boost from Home Assistant; a command that the broker had kept starts none") {
    Bench bench;
    bench.send("boost", "on", true);
    CHECK(bench.house.done.empty());
    REQUIRE(take_notes().size() == 1);
    bench.send("boost", "on");
    CHECK(bench.house.done == Lines{"hold"});
    CHECK(bench.house.hold_wanted.mode == HoldMode::Boost);
    CHECK(take_notes().empty());
    bench.house.live.hold.mode = HoldMode::Boost;  // the application tells that it runs: once is enough
    bench.send("boost", "on");
    CHECK(bench.house.done == Lines{"hold"});
    bench.send("boost", "off");
    CHECK(bench.house.done == Lines{"hold", "hold"});
    CHECK(bench.house.hold_wanted.mode == HoldMode::Off);
}

TEST_CASE("a command that the broker had kept is ignored with a line that names it, not what it says") {
    Bench bench;
    for (const char* const command : {"mode", "chmax", "btnDisplayOff", "config", "schedule"}) {
        bench.send(command, R"({"webAuthPass":"secret"})", true);
        CHECK(take_notes() == Lines{"ignored, because the broker had kept it: " + std::string(command)});
    }
    CHECK(bench.house.done.empty());
}

TEST_CASE("a temperature that the broker had kept counts until the first live one, and is no measure for it") {
    for (const char* const command : {"temperature", "outside_temperature"}) {
        INFO(command);
        Bench bench;
        auto& sensors = bench.house.sensor_pass();
        auto& used = std::string_view(command) == "temperature" ? sensors.pushed_room() : sensors.pushed_outside();
        used.enable(true);
        bench.send(command, "5", true);
        CHECK(used.reading(1500).value_c == 5.0F);
        bench.send(command, "21");
        CHECK(used.reading(1500).value_c == 21.0F);
        CHECK(take_notes().empty());
        bench.send(command, "5", true);
        CHECK(used.reading(1500).value_c == 21.0F);
        CHECK(take_notes() == Lines{"ignored, because the broker had kept it: " + std::string(command)});
    }
}

TEST_CASE("the switch ends a boost only; the preset ends every hold") {
    Bench bench;
    for (const HoldMode running : {HoldMode::Off, HoldMode::Away, HoldMode::Vacation}) {
        bench.house.live.hold.mode = running;
        bench.send("boost", "off");
        CHECK(bench.house.done.empty());
    }
    bench.send("preset", "none");
    CHECK(bench.house.done == Lines{"hold"});
    CHECK(bench.house.hold_wanted.mode == HoldMode::Off);
}

TEST_CASE("a hold that the application refuses gives one line in the log") {
    Bench bench;
    bench.house.hold_answer = ot3::settings::Refusal::NoHold;
    bench.send("boost", "on");
    const Lines notes = take_notes();
    REQUIRE(notes.size() == 1);
    CHECK(notes.front() == "refused: " + std::string(text_of(ot3::settings::Refusal::NoHold)));
}

TEST_CASE("the limits of the boiler count for the manual setpoint") {
    Bench bench;
    bench.house.live.boiler.ch_upper_c = 60;
    bench.send("targetTemperature_manual", "75");
    const float with_limit = bench.house.values.get<Id::ManualSetpoint>();
    bench.house.live.boiler.ch_upper_c = 70;
    bench.send("targetTemperature_manual", "75");
    CHECK(bench.house.values.get<Id::ManualSetpoint>() > with_limit);
}

TEST_CASE("config: settings, integral and log stream at once, and one line for what was not taken") {
    Bench bench;
    bench.send("config", R"({"mqttPort":1884,"pidIntegral":12.5,"otLogStream":true})");
    CHECK(bench.house.values.get<Id::MqttPort>() == 1884);
    CHECK(bench.house.done == Lines{"set integral 12.500000"});
    CHECK(take_notes() == Lines{"config: otLogStream does nothing here, it sent the OpenTherm log to the vendor"});
    bench.house.takes_integral = false;
    bench.send("config", R"({"pidIntegral":12.5,"otLogStream":false})");
    CHECK(take_notes() == Lines{"config: pidIntegral cannot be set now"});
    bench.send("config", R"({"mqttPort":"x"})");
    CHECK(take_notes() == Lines{"config: not taken: mqttPort "});
    bench.send("config", "{");
    REQUIRE(take_notes().size() == 1);
}

TEST_CASE("config: our own settings do not act while they cannot be stored, and the log names them") {
    Bench bench;
    bench.house.values.mark_unset(Id::PidFloor);
    bench.house.stores_own_settings = false;
    const std::string body = R"({"pidFloor":37,"boostMinutes":90,"chMax":55})";
    bench.send("config", body);
    CHECK(take_notes() == Lines{"config: not taken: boostMinutes pidFloor "});
    CHECK(bench.house.values.get<Id::ChLimit>() == 55.0F);
    CHECK(bench.house.values.get<Id::PidFloor>() == 0.0F);
    CHECK(bench.house.values.is_unset(Id::PidFloor));
    CHECK(bench.house.values.get<Id::BoostMinutes>() == 60);

    bench.house.stores_own_settings = true;
    bench.send("config", body);
    CHECK(take_notes().empty());
    CHECK(bench.house.values.get<Id::PidFloor>() == 37.0F);
    CHECK(bench.house.values.get<Id::BoostMinutes>() == 90);
}

TEST_CASE("a new password is hashed outside of the main loop and then stored") {
    Bench bench;
    bench.send("config", R"({"webAuthPass":"abc"})");
    CHECK_FALSE(bench.crypto.was_in_job);
    const std::string stored(bench.house.values.get<Id::WebAuthHash>());
    CHECK(stored.size() == PasswordHash::kTextLength);
    CHECK(read_password_hash(stored) ==
          new_password_hash(bench.crypto, {.type = ot3::JsonValue::Type::Text, .raw = "abc"}));
    CHECK(bench.house.jobs == 2);
    CHECK(take_notes().empty());
}

TEST_CASE("a command that comes while the main loop has no time is lost, with a line in the log") {
    Bench bench;
    bench.house.is_busy = true;
    bench.send("max_modulation", "55");
    bench.house.is_busy = false;
    CHECK_FALSE(bench.house.values.get<Id::ModLevel>() == 55);
    CHECK(take_notes() == Lines{"the main loop had no time, dropped: max_modulation"});
}

TEST_CASE("a long message comes in pieces, a too long one is dropped with one line in the log") {
    Bench bench;
    const std::string topic = Bench::topic_of("config");
    const std::string text = R"({"mqttPort":1885,"skd":")" + std::string(3000, 'x') + "\"}";
    bench.commands.take(
        {.topic = topic, .payload = std::string_view(text).substr(0, 2000), .total = text.size(), .retained = kFresh});
    CHECK(bench.house.jobs == 0);
    bench.commands.take({.topic = {},
                         .payload = std::string_view(text).substr(2000),
                         .offset = 2000,
                         .total = text.size(),
                         .retained = kFresh});
    CHECK(bench.house.jobs == 1);
    CHECK(bench.house.values.get<Id::MqttPort>() == 1885);
    static_cast<void>(take_notes());
    bench.commands.take({.topic = topic, .payload = "{", .total = ot3::mqtt::kLongestIncoming + 1, .retained = kFresh});
    bench.commands.take(
        {.topic = {}, .payload = "}", .offset = 1, .total = ot3::mqtt::kLongestIncoming + 1, .retained = kFresh});
    CHECK(take_notes() == Lines{"message is too long and was dropped: config"});
    CHECK(bench.house.jobs == 1);
}

TEST_CASE("no line in the log names the number of the unit, which is in the topics (decision 80)") {
    const std::string number(kId.text());
    REQUIRE(has(Bench::topic_of("mode"), number));
    Bench bench;
    bench.send("mode", "heat", true);
    bench.send("max_modulation", "warm");
    bench.send("temperature", "warm");
    bench.send("boost", "on", true);
    bench.commands.take({.topic = Bench::topic_of("config"),
                         .payload = "{",
                         .total = ot3::mqtt::kLongestIncoming + 1,
                         .retained = kFresh});
    bench.house.is_busy = true;
    bench.send("DHWSetpoint", "45");
    const Lines notes = take_notes();
    CHECK(notes.size() == 6);
    for (const std::string& line : notes) {
        CAPTURE(line);
        CHECK_FALSE(has(line, number));
        CHECK_FALSE(has(line, "/"));
    }
}

}  // namespace
