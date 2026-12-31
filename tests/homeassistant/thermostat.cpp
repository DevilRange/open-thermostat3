// The MQTT side of the thermostat on a computer: our real core with lines in place of the network. mqtt_device.py is
// the connection.
//
// In, one per line:   connect | lost | restart | skip SECONDS | will
//                     msg RETAINED TOPIC HEX | settings JSON | live JSON | log ENTRIES | integral TEXT
// Out, one per line:  pub RETAINED TOPIC HEX | sub FILTER | will TOPIC HEX | break | note TEXT | done
// Call: ha_thermostat MAC [original]. With `original` every fix is off, and it acts as firmware 3.0.0 (proven by
// tests/parity/mqtt).
#include <poll.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <iostream>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include "json.h"
#include "live_values.h"
#include "original_behaviour.h"
#include "ot3/mqtt_commands.h"
#include "ot3/mqtt_log.h"
#include "ot3/mqtt_session.h"
#include "ot3/room_schedule.h"
#include "plan_in_memory.h"
#include "settings_original.h"

namespace {

using namespace ot3;
using json::Value;
using settings::Id;

std::string to_hex(std::string_view bytes) {
    constexpr std::string_view kDigits = "0123456789abcdef";
    std::string result;
    for (const char byte : bytes) {
        const auto code = static_cast<unsigned char>(byte);
        result += kDigits[code >> 4U];
        result += kDigits[code & 0x0FU];
    }
    return result.empty() ? "-" : result;
}

std::string from_hex(std::string_view text) {
    std::string result;
    for (std::size_t i = 0; text != "-" && i + 1 < text.size(); i += 2) {
        unsigned code = 0;
        std::from_chars(text.data() + i, text.data() + i + 2, code, 16);
        result += static_cast<char>(code);
    }
    return result;
}

void say(const std::string& line) {
    std::cout << line << '\n';
}

class Lines final : public mqtt::Broker {
public:
    [[nodiscard]] bool publish(const mqtt::Message& message) override {
        say("pub " + std::string(message.retained ? "1 " : "0 ") + std::string(message.topic) + " " +
            to_hex(message.payload));
        return true;
    }
    void subscribe(std::string_view filter) override { say("sub " + std::string(filter)); }
    void report_too_long(std::string_view topic) override { say("note too long: " + std::string(topic)); }
};

mqtt::DeviceId device_of(std::string_view digits) {
    mqtt::MacAddress mac{};
    const std::string bytes = from_hex(digits);
    for (std::size_t i = 0; i < mac.size() && i < bytes.size(); ++i) {
        mac.at(i) = static_cast<std::uint8_t>(bytes[i]);
    }
    return mqtt::DeviceId(mac);
}

/// Changes settings by the original's keys.
void change(settings::Settings& settings, const Value& values) {
    for (const auto& [key, value] : values.members()) {
        const std::optional<Id> id = settings::find_key(key);
        if (!id.has_value()) {
            say("note unknown setting " + key);
            continue;
        }
        settings::Value typed;
        switch (settings::type_of(*id)) {
            case settings::Type::Flag:
                typed = value.number() != 0.0;
                break;
            case settings::Type::Byte:
                typed = value.integer<std::uint8_t>();
                break;
            case settings::Type::Whole:
                typed = value.integer<std::int32_t>();
                break;
            case settings::Type::Number:
                typed = static_cast<float>(value.number());
                break;
            case settings::Type::Text:
                typed = std::string_view(value.text());
                break;
        }
        if (!settings.set(*id, typed)) {
            say("note no room for " + key);
        }
    }
}

class Thermostat {
public:
    Thermostat(std::string_view mac, bool is_original)
        : id_(device_of(mac)),
          origin_(is_original ? mqtt::Origin{.name = "DIYLESS", .url = "https://diyless.com", .version = "3.0.0"}
                              : mqtt::Origin{.name = "Open Thermostat 3", .url = "", .version = "0.1.0"}),
          link_fixes_(is_original ? test::as_the_original() : Deviations{}) {
        if (is_original) {
            fixes_ = {.mqtt = test::all_off<mqtt::MqttDeviations>(),
                      .settings = test::kAsTheOriginal,
                      .schedule = test::kScheduleAsTheOriginal};
        }
        live_.integral = 0.0F;
        live_.integral_restored = true;
        live_.boiler.max_ch_setpoint_c = 75;
        live_.boiler.max_ch_setpoint_is_known = true;
        live_.boiler.ch_upper_is_known = true;
        live_.boiler.exhaust_is_known = is_original;  // it tells its start values like values of the boiler
        for (link::BoilerValue* const value :
             {&live_.boiler.flow_c, &live_.boiler.return_c, &live_.boiler.dhw_c, &live_.boiler.dhw2_c,
              &live_.boiler.outside_c, &live_.boiler.pressure_bar}) {
            value->state = is_original ? link::ValueState::Valid : link::ValueState::NeverSent;
        }
        start();
    }

    void take(const std::string& line) {
        std::istringstream words(line);
        std::string word;
        words >> word;
        if (word == "connect") {
            session_->connected(settings_, broker_);
        } else if (word == "will") {
            if (const auto will = session_->last_will(settings_, buffer_)) {
                say("will " + std::string(will->topic.view()) + " " + to_hex(will->payload));
            }
        } else if (word == "lost") {
            session_->disconnected();
        } else if (word == "restart") {
            offset_ms_ = 5000 - monotonic_ms();
            start();
        } else if (word == "skip") {
            int seconds = 0;
            words >> seconds;
            for (int i = 0; i < seconds; ++i) {
                offset_ms_ += 1000;
                offset_s_ += 1;
                run_schedule();
            }
        } else if (word == "msg") {
            std::string retained;
            std::string topic;
            std::string payload;
            words >> retained >> topic >> payload;
            command(topic, from_hex(payload), retained == "1");
        } else if (word == "settings") {
            change(settings_, json::parse(line.substr(word.size())));
        } else if (word == "live") {
            for (const std::string& name : test::set_live(live_, json::parse(line.substr(word.size())))) {
                say("note unknown value " + name);
            }
        } else if (word == "log") {
            int count = 0;
            words >> count;
            for (int i = 0; i < count; ++i) {
                log_.push_back({.time_ms = now_ms() + static_cast<std::uint32_t>(i),
                                .word = i % 2 == 0 ? 0x00190000U : 0xC0192A80U,
                                .from_boiler = i % 2 != 0});
            }
        } else if (word == "integral") {
            std::string text;
            words >> text;
            if (!session_->send_integral(text, outbox_)) {
                say("note the integral was not taken");
            }
        } else {
            say("note unknown line " + word);
        }
        say("done");
    }

    void pass() {
        run_schedule();
        live_.uptime_s = now_ms() / 1000;
        const schedule::Hold& hold = schedule_->hold();
        live_.hold = {.mode = hold.mode(), .temperature_c = hold.temperature_c(), .until_s = hold.until_s()};
        if (session_->pass(now_ms(), settings_, live_, log_, outbox_)) {
            log_.clear();
        }
        if (session_->must_reconnect(settings_)) {
            session_->disconnected();
            say("break");
        }
    }

private:
    static std::int64_t monotonic_ms() {
        return std::chrono::duration_cast<std::chrono::milliseconds>(
                   std::chrono::steady_clock::now().time_since_epoch())
            .count();
    }
    [[nodiscard]] std::uint32_t now_ms() const { return static_cast<std::uint32_t>(monotonic_ms() + offset_ms_); }
    [[nodiscard]] std::int64_t unix_s() const {
        return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch())
                   .count() +
               offset_s_;
    }

    /// As after a power cut: settings and hold are kept, everything else is new.
    void start() {
        schedule_ = std::make_unique<schedule::RoomSchedule>(settings_, storage_, fixes_.schedule);
        session_ = std::make_unique<mqtt::Session>(id_, origin_, fixes_.mqtt, link_fixes_);
    }

    void run_schedule() {
        schedule_->pass(settings_, {.now_ms = now_ms(),
                                    .unix_s = unix_s(),
                                    .room_c = live_.room.raw_c,
                                    .room_known = live_.room.valid,
                                    .on_fallback = live_.room_fallback,
                                    .is_corrected = false,
                                    .outside_c = live_.outside_c});
    }

    /// As firmware/components/network/mqtt/commands.cpp does it.
    void command(const std::string& topic, const std::string& payload, bool retained) {
        using Kind = mqtt::Order::Kind;
        const bool with_id = settings_.get<Id::MqttIdTopics>();
        const mqtt::Recipient recipient{
            .id = id_, .had_id_at_start = with_id, .schedule_had_id = with_id, .hold = schedule_->hold().mode()};
        const std::uint32_t before = settings_.revision();
        mqtt::Order order = mqtt::take_message(settings_, recipient, {topic, payload, retained}, live_.boiler, fixes_);
        if (order.kind == Kind::RoomSetpoint) {
            schedule_->set_setpoint(order.temperature_c, settings_, unix_s());
        } else if (order.kind == Kind::RoomTemperature) {
            live_.room = {.raw_c = order.temperature_c, .valid = true, .ready = true, .failed = false};
            live_.room_filtered_c = order.temperature_c;
        } else if (order.kind == Kind::OutsideTemperature) {
            live_.outside_c = order.temperature_c;
        } else if (order.kind == Kind::Hold ||
                   (order.kind == Kind::EndBoost && schedule_->hold().mode() == schedule::HoldMode::Boost)) {
            order.refusal = schedule_->request(order.hold, settings_, unix_s());
        }
        say("note order " + std::to_string(static_cast<int>(order.kind)) + " settings " +
            (settings_.revision() == before ? "same" : "changed") + " refusal " +
            std::to_string(static_cast<int>(order.refusal)));
    }

    mqtt::DeviceId id_;
    mqtt::Origin origin_;
    Deviations link_fixes_;
    mqtt::CommandFixes fixes_;
    settings::Settings settings_;
    test::PlanInMemory storage_;
    mqtt::LiveValues live_;
    std::vector<link::TrafficEntry> log_;
    Lines broker_;
    std::array<char, mqtt::kMessageBuffer> buffer_{};
    mqtt::Outbox outbox_{broker_, buffer_};
    std::unique_ptr<schedule::RoomSchedule> schedule_;
    std::unique_ptr<mqtt::Session> session_;
    std::int64_t offset_ms_ = 5000 - monotonic_ms();
    std::int64_t offset_s_ = 0;
};

}  // namespace

int main(int count, char** arguments) {
    const std::vector<std::string> words(arguments, arguments + count);
    if (words.size() < 2) {
        std::cerr << "ha_thermostat MAC [original]\n";
        return 2;
    }
    const auto thermostat = std::make_unique<Thermostat>(words[1], words.size() > 2 && words[2] == "original");
    using Clock = std::chrono::steady_clock;
    constexpr std::chrono::milliseconds kPeriod{mqtt::kPassMs};
    Clock::time_point next = Clock::now();
    std::string received;
    while (true) {
        const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(next - Clock::now());
        pollfd input{.fd = STDIN_FILENO, .events = POLLIN, .revents = 0};
        if (poll(&input, 1, std::max(0, static_cast<int>(left.count()))) > 0) {
            std::array<char, 65536> part{};
            const ssize_t length = read(STDIN_FILENO, part.data(), part.size());
            if (length <= 0) {
                return 0;
            }
            received.append(part.data(), static_cast<std::size_t>(length));
            std::size_t end = 0;
            while ((end = received.find('\n')) != std::string::npos) {
                thermostat->take(received.substr(0, end));
                received.erase(0, end + 1);
            }
        }
        // As on the device a message does not hasten the pass, so an answer takes up to 250 ms.
        if (Clock::now() >= next) {
            next += kPeriod;
            thermostat->pass();
        }
        std::cout.flush();
    }
}
