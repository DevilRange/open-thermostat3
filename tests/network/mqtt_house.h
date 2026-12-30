#pragma once

#include <algorithm>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "connection.h"
#include "ot3/network/unit.h"

/// The two neighbours of the MQTT client: the application and the library.
namespace ot3::test {

/// The application: does every job at once, unless it is busy.
class MqttHouse final : public network::Unit, private network::MainLoop {
public:
    [[nodiscard]] network::Facts facts() const override { return {}; }
    [[nodiscard]] network::Storage storage() const override { return network::Storage::Works; }
    [[nodiscard]] network::StmUpdate update_stm32(std::span<const std::uint8_t> /*program*/) override {
        return network::StmUpdate::Failed;
    }
    [[nodiscard]] update::UpdateLock& update_lock() override { return lock_; }

    settings::Settings values;
    mqtt::LiveValues live;
    std::vector<link::TrafficEntry> log;
    std::string integral;  ///< to be sent; empty: nothing is due
    bool is_busy = false;
    bool in_job = false;
    int jobs = 0;

    std::vector<std::string> done;  ///< what was asked for
    schedule::HoldRequest hold_wanted;
    settings::Refusal hold_answer = settings::Refusal::None;
    bool takes_integral = true;
    bool stores_own_settings = true;
    [[nodiscard]] control::SettingsPass& sensor_pass() { return sensors_; }

private:
    [[nodiscard]] bool carry_out(Call call, void* job) override {
        if (is_busy) {
            return false;
        }
        ++jobs;
        in_job = true;
        call(job, *this);
        in_job = false;
        return true;
    }
    [[nodiscard]] settings::Settings& settings() override { return values; }
    void set_room_setpoint(float value_c) override { done.push_back("room " + std::to_string(value_c)); }
    [[nodiscard]] control::SettingsPass& sensors() override { return sensors_; }
    void ask_display(network::DisplayWish wish) override {
        done.push_back("display " + std::to_string(static_cast<int>(wish)));
    }
    void restart(std::uint32_t /*after_ms*/) override { done.emplace_back("restart"); }
    void reset(network::Reset /*what*/) override { done.emplace_back("reset"); }
    [[nodiscard]] std::uint32_t now_ms() override { return 1000; }
    void read(network::Readings& /*target*/) override { done.emplace_back("read for the web"); }
    void read(mqtt::LiveValues& target) override { target = live; }
    void take_integral_message(std::string_view text) override { done.push_back("integral " + std::string(text)); }
    [[nodiscard]] std::string_view integral_to_send(std::span<char> buffer) override {
        const std::size_t length = integral.copy(buffer.data(), buffer.size());
        integral.clear();
        return {buffer.data(), length};
    }
    [[nodiscard]] std::span<const link::TrafficEntry> traffic_log() override { return log; }
    void burner_sensors_are_gone() override {
        done.emplace_back("burner sensors gone");
        live.burner_was_announced = false;
    }
    void drop_traffic_log(std::size_t entries) override {
        log.erase(log.begin(), log.begin() + static_cast<std::ptrdiff_t>(entries));
    }
    [[nodiscard]] bool set_integral(float value) override {
        done.push_back("set integral " + std::to_string(value));
        return takes_integral;
    }
    [[nodiscard]] bool answer_own_settings(bool /*reset*/) override { return false; }
    [[nodiscard]] bool own_settings_are_stored() override { return stores_own_settings; }
    [[nodiscard]] settings::Refusal hold(const schedule::HoldRequest& wanted) override {
        done.emplace_back("hold");
        hold_wanted = wanted;
        return hold_answer;
    }
    [[nodiscard]] bool act_on_hybrid(network::HybridAction /*action*/) override { return false; }
    [[nodiscard]] bool start_bluetooth_scan() override { return false; }

    update::UpdateLock lock_;
    control::SettingsPass sensors_{Deviations()};
};

/// The library: does nothing by itself, and tells what it was asked for.
class FakeConnection final : public network::Connection {
public:
    using Step = network::LinkReport::Step;

    explicit FakeConnection(const MqttHouse& house) : house_(&house) {}

    struct Login {
        std::string address;
        std::string client_id;
        std::string user;
        std::string password;
        std::string will_topic;
        std::string will;
        std::uint32_t timeout_ms = 0;
    };
    struct Sent {
        std::string topic;
        std::string payload;
        bool retained = false;
    };
    Login login;
    std::vector<std::string> calls;
    std::vector<Sent> sent;
    std::vector<std::string> filters;
    network::LinkReport link;
    network::Hearing heard = network::Hearing::Yes;
    bool accepts = true;  ///< whether the library takes messages
    bool can_begin = true;
    bool waited_in_job = false;  ///< the main loop would have had to wait for the network

    void go_up() { link = {.step = Step::Up}; }
    void go_down(mqtt::ConnectionFault fault = mqtt::ConnectionFault::Transport, std::uint8_t refusal = 0) {
        link = {.step = Step::Down, .has_failed = true, .fault = fault, .refusal = refusal};
    }
    [[nodiscard]] std::vector<std::string> take_calls() { return std::exchange(calls, {}); }

    [[nodiscard]] bool begin(const network::Access& access) override {
        note_call("begin");
        login = {
            .address = access.address,
            .client_id = access.client_id,
            .user = access.user,
            .password = access.password,
            .will_topic = access.will_topic == nullptr ? "" : access.will_topic,
            .will = std::string(access.will),
            .timeout_ms = access.timeout_ms,
        };
        link = {.step = can_begin ? Step::Trying : Step::Down, .has_failed = !can_begin};
        return can_begin;
    }
    void again() override {
        note_call("again");
        link.step = Step::Trying;
    }
    void end() override {
        note_call("end");
        link = {};
    }
    [[nodiscard]] network::LinkReport report() const override { return link; }
    [[nodiscard]] network::Hearing hearing() const override { return heard; }
    [[nodiscard]] bool publish(const mqtt::Message& message) override {
        waited_in_job = waited_in_job || house_->in_job;
        if (link.step != Step::Up || !accepts) {
            return false;
        }
        sent.push_back({std::string(message.topic), std::string(message.payload), message.retained});
        return true;
    }
    void subscribe(std::string_view filter) override {
        waited_in_job = waited_in_job || house_->in_job;
        filters.emplace_back(filter);
    }
    void report_too_long(std::string_view /*topic*/) override {}

private:
    void note_call(const char* name) {
        waited_in_job = waited_in_job || house_->in_job;
        calls.emplace_back(name);
    }

    const MqttHouse* house_;
};

/// The lines that went to the log of the unit since the last call.
[[nodiscard]] std::vector<std::string> take_notes();

[[nodiscard]] inline bool has(const std::string& text, std::string_view part) {
    return text.find(part) != std::string::npos;
}

}  // namespace ot3::test
