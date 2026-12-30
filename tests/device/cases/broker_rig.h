#pragma once

#include <doctest/doctest.h>

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "cases/unit_bench.h"
#include "client.h"
#include "connection.h"
#include "ot3/board/time.h"
#include "ot3/ot_data_id.h"
#include "ot3/ot_frame.h"
#include "reserved_memory.h"
#include "sim/board.h"
#include "sim/kernel.h"
#include "sim/trace.h"

/// The unit with its real MQTT client between a boiler that answers and a broker that takes everything.
namespace ot3::device_test {

/// It is there at once.
class TakingBroker final : public network::Connection {
public:
    struct Taken {
        std::string topic;
        std::string payload;
        bool retained = false;
    };
    std::vector<Taken> taken;
    std::function<void(const Taken&)> on_message = [](const Taken&) {};  ///< at the moment when it comes

    /// The last message on the topic with this end; empty if there is none.
    [[nodiscard]] std::string last(std::string_view topic_end) const {
        for (auto message = taken.rbegin(); message != taken.rend(); ++message) {
            if (message->topic.ends_with(topic_end)) {
                return message->payload;
            }
        }
        return {};
    }

    [[nodiscard]] bool begin(const network::Access& /*access*/) override {
        link_.step = network::LinkReport::Step::Up;
        return true;
    }
    void again() override { link_.step = network::LinkReport::Step::Up; }
    void end() override { link_ = {}; }
    [[nodiscard]] network::LinkReport report() const override { return link_; }
    [[nodiscard]] network::Hearing hearing() const override { return network::Hearing::Yes; }
    [[nodiscard]] bool publish(const mqtt::Message& message) override {
        taken.push_back({std::string(message.topic), std::string(message.payload), message.retained});
        on_message(taken.back());
        return true;
    }
    void subscribe(std::string_view /*filter*/) override {}
    /// The connection is lost, once.
    void break_off() {
        link_.step = network::LinkReport::Step::Down;
        link_.has_failed = true;
    }
    void report_too_long(std::string_view /*topic*/) override {}

private:
    network::LinkReport link_;
};

/// Too large for a stack.
class BrokerRig {
public:
    /// The unit starts with these settings of type u8 in its storage, besides the address of the broker.
    static void run(const std::map<std::string, std::uint8_t>& stored, std::uint32_t longest_ms,
                    const std::function<void(BrokerRig&)>& body) {
        const auto store = [&stored](sim::Board& board) {
            for (const auto& [key, value] : stored) {
                board.flash_namespace("ot-thermostat")[key] = {.type = 'b', .content = sim::Bytes{value}};
            }
        };
        run_prepared(store, longest_ms, body);
    }

    /// `prepare`: the board before the start; it knows the address of the broker already.
    static void run_prepared(const std::function<void(sim::Board&)>& prepare, std::uint32_t longest_ms,
                             const std::function<void(BrokerRig&)>& body) {
        sim::Trace trace;
        sim::Kernel kernel(trace);
        sim::Board board(kernel);
        auto& flash = board.flash_namespace("ot-thermostat");
        flash["mqttIp"] = {.type = 's', .content = {'h', 'a', 0}};
        flash["mqttIdTopics"] = {.type = 'b', .content = sim::Bytes{1}};
        prepare(board);
        bool finished = false;
        kernel.start_main([&] {
            const auto rig = std::make_unique<BrokerRig>();
            rig->unit.settings.load();
            rig->unit.start();
            rig->unit.boiler.start(0, {});
            body(*rig);
            finished = true;
            kernel.end_task();
        });
        kernel.run_until(longest_ms);
        CHECK(finished);
    }

    /// The tasks of the unit one after the other, each as often as it comes in the unit.
    void work_for(std::uint32_t time_ms) {
        const std::uint32_t start_ms = board::now_ms();
        for (std::uint32_t now_ms = start_ms; now_ms - start_ms < time_ms; now_ms = board::now_ms()) {
            unit.side.work();
            unit.boiler.read_burner_report(reserved::shown_burner_report());
            if (!is_updating) {
                unit.side.save_burner_mark(now_ms);
            }
            static_cast<void>(unit.room.sensors().run(now_ms, app::control_settings(unit.values), true, {}, builtin_));
            if (now_ms >= boiler_due_ms_) {
                const auto pass = unit.main_loop_and_boiler(now_ms);
                boiler_due_ms_ = now_ms + pass.sleep_ms;
                if (pass.send) {
                    note('T', pass.word);
                    answer(now_ms, pass.word);
                }
            }
            client.pass(now_ms, {.is_up = has_network, .signal_dbm = -61});
            board::wait_ms(mqtt::kPassMs - (board::now_ms() - now_ms));
        }
    }

    UnitBench unit;
    TakingBroker broker;
    network::ClientMemory memory;
    network::MqttClient client{unit.unit(),
                               broker,
                               {.id = mqtt::DeviceId(mqtt::MacAddress{1, 2, 3, 4, 5, 6}),
                                .origin = {.name = "test", .url = {}, .version = "1"}},
                               memory};
    bool is_boiler_silent = false;
    bool has_network = true;
    bool is_updating = false;        ///< an update needs the flash
    std::uint16_t exhaust_data = 0;  ///< what the boiler answers to message 33
    std::vector<std::string> words;  ///< all that were on the line, `T` or `B` and 8 digits
    std::vector<std::uint32_t> times_ms;

private:
    /// A sensor that nobody has connected.
    class NoBuiltinSensor final : public control::BuiltinSensorPort {
        [[nodiscard]] bool initialise() override { return false; }
        [[nodiscard]] bool start_measurement() override { return false; }
        [[nodiscard]] control::RawMeasurement read_measurement() override { return {}; }
    };

    void note(char direction, std::uint32_t word) {
        std::array<char, 16> text{};
        CHECK(std::snprintf(text.data(), text.size(), "%c%08x", direction, static_cast<unsigned>(word)) == 9);
        words.emplace_back(text.data());
        times_ms.push_back(board::now_ms());
    }

    /// The boiler knows every message and repeats the value it was asked with, except for the exhaust temperature.
    void answer(std::uint32_t now_ms, std::uint32_t question) {
        if (is_boiler_silent) {
            return;
        }
        const link::Frame asked = link::parse_word(question);
        const auto type =
            asked.type == link::MessageType::WriteData ? link::MessageType::WriteAck : link::MessageType::ReadAck;
        const std::uint16_t data = asked.data_id == link::data_id::kExhaustTemperature ? exhaust_data : asked.data;
        std::uint32_t word =
            (static_cast<std::uint32_t>(type) << 28U) | (static_cast<std::uint32_t>(asked.data_id) << 16U) | data;
        if (!link::has_good_parity(word)) {
            word |= 0x80000000U;
        }
        board::wait_ms(1);
        unit.boiler.take_answer(now_ms + 1, {.word = word, .status = link::answer_status::kSuccess});
        note('B', word);
    }

    NoBuiltinSensor builtin_;
    std::uint32_t boiler_due_ms_ = 0;  // when the OpenTherm task wakes
};

}  // namespace ot3::device_test
