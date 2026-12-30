// The connection on esp-mqtt, with a library that only takes notes. The real one runs in the emulator
// (tests/network/emulated/mqtt_check.py), where the watchdog does not bite; so what keeps it quiet is checked here.
#include <doctest/doctest.h>
#include <esp_crt_bundle.h>
#include <esp_task_wdt.h>

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "esp_connection.h"
#include "mqtt_house.h"

/// What the library calls a client.
struct esp_mqtt_client {
    esp_mqtt_client_config_t config{};
    esp_event_handler_t handler = nullptr;
    void* argument = nullptr;
    std::vector<std::string> calls;  ///< of library and watchdog
    bool can_init = true;
    esp_err_t start_answer = ESP_OK;
    int send_answer = 0;  ///< to a message
    int subscribe_answer = 0;
    bool payload_was_null = false;
};

namespace {

using namespace ot3;
using network::Hearing;
using network::LinkReport;
using ot3::test::take_notes;
using Calls = std::vector<std::string>;
using Step = LinkReport::Step;

esp_mqtt_client& library() {
    static esp_mqtt_client client;
    return client;
}
void note_call(std::string call) {
    library().calls.push_back(std::move(call));
}

class NoCrypto final : public network::Crypto {
public:
    void fill_with_random(std::span<std::uint8_t> /*target*/) override {}
    void start_hash() override {}
    void add_to_hash(std::span<const std::uint8_t> /*piece*/) override {}
    [[nodiscard]] network::Digest finish_hash() override { return {}; }
};

struct Bench {
    Bench() { library() = {}; }
    [[nodiscard]] bool begin() {
        return connection.begin({.address = "mqtt://192.0.2.7:1883",
                                 .client_id = "01:02",
                                 .user = "",
                                 .password = "secret",
                                 .timeout_ms = 60'000,
                                 .will_topic = "a/avail",
                                 .will = std::string_view("{}and more").substr(0, 2)});
    }
    void event(std::int32_t id, esp_mqtt_event_t data = {}) {
        library().handler(library().argument, "MQTT_EVENTS", id, &data);
    }
    void fault(esp_mqtt_error_type_t type, esp_mqtt_connect_return_code_t code = MQTT_CONNECTION_ACCEPTED) {
        esp_mqtt_error_codes_t error{.error_type = type, .connect_return_code = code};
        esp_mqtt_event_t data{};
        data.error_handle = &error;
        event(MQTT_EVENT_ERROR, data);
    }
    /// To a subscription.
    void answer(bool is_refusal) {
        esp_mqtt_error_codes_t error{
            .error_type = is_refusal ? MQTT_ERROR_TYPE_SUBSCRIBE_FAILED : MQTT_ERROR_TYPE_NONE,
            .connect_return_code = MQTT_CONNECTION_ACCEPTED,
        };
        esp_mqtt_event_t data{};
        data.error_handle = &error;
        event(MQTT_EVENT_SUBSCRIBED, data);
    }
    /// A message, in two pieces if `first` is not its whole size. The library gives the topic only with the first one.
    void receive(std::string topic, std::string payload, bool retained, std::size_t first) {
        esp_mqtt_event_t data{};
        data.topic = topic.data();
        data.topic_len = static_cast<int>(topic.size());
        data.data = payload.data();
        data.data_len = static_cast<int>(first);
        data.total_data_len = static_cast<int>(payload.size());
        data.retain = retained;
        event(MQTT_EVENT_DATA, data);
        if (first < payload.size()) {
            data.topic = nullptr;
            data.data += first;
            data.data_len = data.total_data_len - data.data_len;
            data.current_data_offset = static_cast<int>(first);
            event(MQTT_EVENT_DATA, data);
        }
    }
    /// Up, and the task is watched.
    void connect() {
        REQUIRE(begin());
        event(MQTT_EVENT_CONNECTED);
        connection.return_to_watch();
        library().calls.clear();
    }
    Calls take_calls() { return std::exchange(library().calls, {}); }

    ot3::test::MqttHouse house;
    NoCrypto crypto;
    std::array<char, 100> memory{};
    network::Commands commands{house, crypto, mqtt::DeviceId(mqtt::MacAddress{1, 2, 3, 4, 5, 6}), memory};
    network::EspConnection connection{commands};
};

TEST_CASE("the library gets the login and the last will, and never connects by itself") {
    Bench bench;
    REQUIRE(bench.begin());
    CHECK(bench.take_calls() == Calls{"unwatch", "init", "register", "start"});
    const esp_mqtt_client_config_t& config = library().config;
    CHECK(std::string(config.broker.address.uri) == "mqtt://192.0.2.7:1883");
    CHECK(config.broker.verification.crt_bundle_attach == esp_crt_bundle_attach);
    CHECK(std::string(config.credentials.client_id) == "01:02");
    CHECK(std::string(config.credentials.username).empty());  // no null pointer: that would mean "as before"
    CHECK(std::string(config.credentials.authentication.password) == "secret");
    CHECK(config.session.keepalive == 20);
    CHECK(std::string(config.session.last_will.topic) == "a/avail");
    CHECK(config.session.last_will.msg_len == 2);
    CHECK(config.session.last_will.retain == 1);
    CHECK(config.network.timeout_ms == 60'000);
    CHECK(config.network.disable_auto_reconnect);
    CHECK(config.task.priority == 2);  // below the boiler's task
    CHECK(bench.connection.report().step == Step::Trying);
}

TEST_CASE("a library that cannot begin gives its memory back and counts as a failure") {
    for (const bool has_client : {false, true}) {
        Bench bench;
        library().can_init = has_client;
        library().start_answer = ESP_FAIL;
        CHECK_FALSE(bench.begin());
        CHECK(library().calls.back() == (has_client ? "destroy" : "init"));
        CHECK(bench.connection.report().step == Step::Down);
        CHECK(bench.connection.report().has_failed);
        CHECK(bench.connection.report().fault == mqtt::ConnectionFault::Other);
    }
}

TEST_CASE("the reason of a break stays until the connection is up again") {
    struct Row {
        esp_mqtt_error_type_t type;
        esp_mqtt_connect_return_code_t code;
        mqtt::ConnectionFault fault;
        int refusal;
    };
    for (const Row& row :
         {Row{MQTT_ERROR_TYPE_TCP_TRANSPORT, MQTT_CONNECTION_ACCEPTED, mqtt::ConnectionFault::Transport, 0},
          Row{MQTT_ERROR_TYPE_CONNECTION_REFUSED, MQTT_CONNECTION_REFUSE_NOT_AUTHORIZED, mqtt::ConnectionFault::Refused,
              5},
          Row{MQTT_ERROR_TYPE_NONE, MQTT_CONNECTION_ACCEPTED, mqtt::ConnectionFault::Other, 0}}) {
        Bench bench;
        REQUIRE(bench.begin());
        bench.fault(row.type, row.code);
        CHECK(bench.connection.report().step == Step::Trying);  // the event for the break follows
        bench.event(MQTT_EVENT_DISCONNECTED);
        LinkReport report = bench.connection.report();
        CHECK(report.step == Step::Down);
        CHECK(report.has_failed);
        CHECK(report.fault == row.fault);
        CHECK(report.refusal == row.refusal);
        bench.take_calls();
        bench.connection.again();
        CHECK(bench.take_calls() == Calls{"reconnect"});
        report = bench.connection.report();
        CHECK(report.step == Step::Trying);
        CHECK(report.fault == row.fault);
        bench.event(MQTT_EVENT_CONNECTED);
        CHECK(bench.connection.report().step == Step::Up);
        CHECK_FALSE(bench.connection.report().has_failed);
        bench.event(MQTT_EVENT_DISCONNECTED);  // without a reason
        CHECK(bench.connection.report().fault == mqtt::ConnectionFault::Unknown);
    }
}

TEST_CASE("the connection knows whether the broker has taken both subscriptions") {
    for (const int refused : {-1, 0, 1}) {
        INFO(refused);
        Bench bench;
        bench.connect();
        for (const char* const filter : {"a/#", "b"}) {
            bench.connection.subscribe(filter);
            CHECK(bench.connection.hearing() == Hearing::Waiting);
        }
        for (int i = 0; i < 2; ++i) {
            CHECK(bench.connection.hearing() == Hearing::Waiting);
            bench.answer(i == refused);
        }
        CHECK(bench.connection.hearing() == (refused < 0 ? Hearing::Yes : Hearing::Refused));
        CHECK(bench.connection.report().step == Step::Up);
        // The next connection starts anew.
        bench.event(MQTT_EVENT_DISCONNECTED);
        CHECK(bench.connection.report().fault == mqtt::ConnectionFault::Unknown);
        bench.connection.again();
        bench.event(MQTT_EVENT_CONNECTED);
        bench.connection.subscribe("a/#");
        CHECK(bench.connection.hearing() == Hearing::Waiting);
        bench.answer(false);
        CHECK(bench.connection.hearing() == Hearing::Yes);
    }
}

TEST_CASE("a subscription that the library cannot ask for has failed until the next connection") {
    Bench bench;
    bench.connect();
    library().subscribe_answer = -1;
    const mqtt::DeviceId id(mqtt::MacAddress{1, 2, 3, 4, 5, 6});
    bench.connection.subscribe(mqtt::Topics(id, true).all_commands().view());
    CHECK(take_notes() == Calls{"could not subscribe: #"});  // without the number of the unit (decision 80)
    bench.connection.report_too_long(mqtt::Topics(id, true).schedule().view());
    CHECK(take_notes() == Calls{"message is too long and is not sent: schedule"});
    library().subscribe_answer = 0;
    bench.connection.subscribe("b");
    bench.answer(false);
    CHECK(bench.connection.hearing() == Hearing::Failed);
    bench.event(MQTT_EVENT_CONNECTED);
    CHECK(bench.connection.hearing() == Hearing::Yes);
}

TEST_CASE("messages go out only while the connection is up") {
    Bench bench;
    REQUIRE(bench.begin());
    const mqtt::Message message{.topic = std::string_view("a/bcd").substr(0, 3), .payload = "text", .retained = true};
    bench.take_calls();
    CHECK_FALSE(bench.connection.publish(message));
    CHECK(bench.take_calls().empty());
    bench.connect();
    CHECK(bench.connection.publish(message));
    CHECK(bench.take_calls() == Calls{"unwatch", "publish a/b text 0 1"});
    CHECK(bench.connection.publish({.topic = "c", .payload = "", .retained = false}));
    CHECK(bench.take_calls() == Calls{"publish c  0 0"});
    CHECK(library().payload_was_null);  // otherwise the library looks for a zero byte
    library().send_answer = -1;
    CHECK_FALSE(bench.connection.publish(message));
    CHECK_FALSE(bench.connection.publish({.topic = std::string(1000, 't'), .payload = "x", .retained = false}));
}

TEST_CASE("everything that can wait for the broker does so without the watchdog") {
    Bench bench;
    bench.connect();
    bench.connection.subscribe("a/#");
    static_cast<void>(bench.connection.publish({.topic = "a", .payload = "b", .retained = false}));
    CHECK(bench.take_calls() == Calls{"unwatch", "subscribe a/#", "publish a b 0 0"});
    bench.connection.return_to_watch();
    bench.connection.return_to_watch();  // a pass in which nothing was sent
    CHECK(bench.take_calls() == Calls{"watch"});
    bench.connection.end();
    CHECK(bench.take_calls() == Calls{"unwatch", "destroy"});
    CHECK(bench.connection.report().step == Step::None);
}

TEST_CASE("a message in two pieces is one message") {
    Bench bench;
    bench.connect();
    const std::string topic = "diyless_thermostat_010203040506/cmnd/things/thermostat/properties/preset";
    bench.receive(topic, "vacation", false, 3);
    CHECK(bench.house.done == Calls{"hold"});
    CHECK(bench.house.hold_wanted.mode == schedule::HoldMode::Vacation);
}

TEST_CASE("a received message keeps its mark: a Boost that the broker had kept starts nothing (F09)") {
    Bench bench;
    bench.connect();
    const std::string topic = "diyless_thermostat_010203040506/cmnd/things/thermostat/properties/boost";
    bench.receive(topic, "on", true, 2);
    CHECK(bench.house.done.empty());
    CHECK(take_notes().size() == 1);
    bench.receive(topic, "on", false, 2);
    CHECK(bench.house.done == Calls{"hold"});
    CHECK(bench.house.hold_wanted.mode == schedule::HoldMode::Boost);
}

}  // namespace

esp_err_t esp_crt_bundle_attach(void* /*config*/) {
    return ESP_OK;
}
esp_err_t esp_task_wdt_add(TaskHandle_t /*task*/) {
    note_call("watch");
    return ESP_OK;
}
esp_err_t esp_task_wdt_delete(TaskHandle_t /*task*/) {
    note_call("unwatch");
    return ESP_OK;
}
esp_mqtt_client_handle_t esp_mqtt_client_init(const esp_mqtt_client_config_t* config) {
    note_call("init");
    library().config = *config;
    return library().can_init ? &library() : nullptr;
}
esp_err_t esp_mqtt_client_register_event(esp_mqtt_client_handle_t client, esp_mqtt_event_id_t event,
                                         esp_event_handler_t handler, void* argument) {
    note_call("register");
    client->handler = event == MQTT_EVENT_ANY ? handler : nullptr;
    client->argument = argument;
    return ESP_OK;
}
esp_err_t esp_mqtt_client_start(esp_mqtt_client_handle_t client) {
    note_call("start");
    return client->start_answer;
}
esp_err_t esp_mqtt_client_reconnect(esp_mqtt_client_handle_t /*client*/) {
    note_call("reconnect");
    return ESP_OK;
}
esp_err_t esp_mqtt_client_destroy(esp_mqtt_client_handle_t /*client*/) {
    note_call("destroy");
    return ESP_OK;
}
int esp_mqtt_client_subscribe_single(esp_mqtt_client_handle_t client, const char* topic, int /*qos*/) {
    note_call("subscribe " + std::string(topic));
    return client->subscribe_answer;
}
int esp_mqtt_client_publish(esp_mqtt_client_handle_t client, const char* topic, const char* data, int length, int qos,
                            int retain) {
    client->payload_was_null = data == nullptr;
    const std::string payload = data == nullptr ? "" : std::string(data, static_cast<std::size_t>(length));
    note_call("publish " + std::string(topic) + " " + payload + " " + std::to_string(qos) + " " +
              std::to_string(retain));
    return client->send_answer;
}
