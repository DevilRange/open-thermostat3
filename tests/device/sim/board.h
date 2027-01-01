#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "mqtt_part.h"
#include "sim/bluetooth_radio.h"
#include "sim/kernel.h"
#include "sim/stm_boot_loader.h"
#include "sim/wifi_radio.h"

namespace ot3::network {
class Unit;
}

namespace ot3::sim {

using Bytes = std::vector<std::uint8_t>;

/// A chip on the I2C bus.
class I2cChip {
public:
    I2cChip() = default;
    I2cChip(const I2cChip&) = delete;
    I2cChip& operator=(const I2cChip&) = delete;
    I2cChip(I2cChip&&) = delete;
    I2cChip& operator=(I2cChip&&) = delete;
    virtual ~I2cChip() = default;
    /// One transfer: what was written, then as many bytes as are read.
    virtual Bytes transfer(std::span<const std::uint8_t> written, std::size_t wanted) = 0;
};

/// A finger on the glass, from and to a time in ms.
struct Finger {
    double from_ms = 0.0;
    double to_ms = 0.0;
    std::uint16_t x = 0;
    std::uint16_t y = 0;
};

/// Why the unit starts, if not by power on, and what the report of a crash holds.
struct LastRun {
    int reset_reason = 0;      ///< esp_reset_reason_t
    std::string last_words{};  ///< of the program that gave up; empty: the report does not have any
    std::string task{};        ///< empty: there is no report
    bool report_is_damaged = false;
    int rom_reason = 1;  ///< soc_reset_reason_t: what the ROM says, which tells more causes apart
};

/// What does not work of the flash storage.
/// All but the last three mean the partition `nvs` of the original. OwnArea: nothing works in our own one, `nvs1`. Its
/// namespaces are called "nvs1/NAME" here.
enum class FlashFault : std::uint8_t {
    None,
    Init,
    Open,
    Read,
    Write,
    WriteText,  ///< texts only: no room for a long one, numbers still fit
    OwnArea,
    OwnAreaMissing,   ///< not in the partition table
    OwnAreaUnusable,  ///< until it is erased
};

/// An entry of NVS: b = u8, i = i32, u = u32, l = i64, s = text with its zero, x = blob.
struct FlashEntry {
    char type = 0;
    Bytes content;
};

/// The serial console.
struct ConsoleText {
    std::string typed;  ///< not read yet
    std::string shown;  ///< written by the console, without the log
    std::uint32_t log_lines = 0;
    bool waits_for_typing = false;    ///< the port cannot be told not to wait
    std::uint32_t read_takes_ms = 0;  ///< the main loop needs time for the parts of a pass; nothing else here does
};

/// The hardware around the ESP32: chips on the I2C bus, STM32 with a boiler behind it. The answers are those of the
/// scenarios of specs/vectors/05e-*.json.
class Board {
public:
    explicit Board(Kernel& kernel);
    Board(const Board&) = delete;
    Board& operator=(const Board&) = delete;
    Board(Board&&) = delete;
    Board& operator=(Board&&) = delete;
    ~Board();
    [[nodiscard]] static Board& current();
    [[nodiscard]] static bool is_there();

    // For the test
    void connect(std::uint8_t address, std::unique_ptr<I2cChip> chip) { chips_[address] = std::move(chip); }
    /// Measures 21.0 degrees, as in the recordings, or another temperature.
    void connect_aht20(std::optional<float> room_c = std::nullopt);
    void connect_gt911(std::uint8_t address, std::vector<Finger> fingers = {});
    void connect_ft6xxx(std::vector<Finger> fingers = {});
    /// The image has been installed by an update and runs for the first time.
    void set_new_version() { new_version_ = true; }
    [[nodiscard]] bool new_version() const { return new_version_; }
    void confirm_version() { new_version_ = false; }
    void set_last_run(LastRun last_run) { last_run_ = std::move(last_run); }
    [[nodiscard]] const std::optional<LastRun>& last_run() const { return last_run_; }
    [[nodiscard]] bool asks_first_for_reset_reason() { return !std::exchange(reset_reason_asked_, true); }
    /// The web server answers the request that the firmware sends to itself.
    void set_web_answers() { web_answers_ = true; }
    [[nodiscard]] bool web_answers() const { return web_answers_; }
    /// The application as the web server sees it, once that has been started. A task of the test can ask it.
    [[nodiscard]] network::Unit& unit() const { return *unit_; }
    void set_unit(network::Unit& unit) { unit_ = &unit; }
    /// A browser sends this request, once, to one of the addresses that the application adds to the web server.
    struct Browser {
        double at_ms = 0;
        std::string address;
        std::string body;
        std::size_t missing_bytes = 0;  ///< the connection breaks before they come
        std::uint32_t pause_ms = 0;     ///< before each piece of 100 bytes
        bool asks_state_first = false;  ///< /ota-state, and this request at once after its answer
    };
    void set_browser(Browser browser) { browser_ = std::move(browser); }
    [[nodiscard]] const std::optional<Browser>& browser() const { return browser_; }
    /// From then on the version in the other slot cannot start.
    void damage_other_slot_at(double milliseconds) { other_slot_breaks_ms_ = milliseconds; }
    [[nodiscard]] bool other_slot_works(double now_ms) const { return now_ms < other_slot_breaks_ms_; }
    /// The vendor's version is in the other slot.
    void set_vendors_in_other_slot() { vendors_in_other_slot_ = true; }
    [[nodiscard]] bool vendors_in_other_slot() const { return vendors_in_other_slot_; }
    /// The STM32 sends nothing by itself.
    void silence_sensors() { sensors_report_ = false; }
    void disconnect_stm32() { stm32_answers_ = false; }
    /// This long after each start of its program the STM32 falls silent, until its next reset. Such a start takes 1 s.
    void hang_stm32_after(double milliseconds) { stm32_hangs_after_ms_ = milliseconds; }
    /// Unasked reports of the STM32, one after the other, with so many bytes a second.
    void flood_from_stm32(double from_ms, double to_ms, double bytes_per_s);
    /// Like the driver: what its buffer and the 128 bytes of the UART cannot hold is lost.
    void set_uart_buffer_bytes(std::size_t bytes) { uart_buffer_bytes_ = bytes; }
    /// The STM32 answers every word with "time-out".
    void disconnect_boiler() { boiler_answers_ = false; }
    /// It is not awake before so many words for the boiler have passed, and misses everything until then.
    void wake_stm32_after(unsigned words) { missed_words_ = words; }
    /// Every chip on the I2C bus is silent from now on.
    void break_i2c_at(double milliseconds) { i2c_breaks_ms_ = milliseconds; }
    /// From now on every transfer waits for its time-out, as with a data line that is held down.
    void hang_i2c(bool hangs) { i2c_hangs_ = hangs; }
    [[nodiscard]] bool i2c_hangs() const { return i2c_hangs_; }
    void break_panel() { panel_works_ = false; }
    /// The clock is right from the start on, as after a restart. Else it is that of the computer.
    void set_clock(std::int64_t unix_s) { clock_at_start_s_ = unix_s; }
    [[nodiscard]] std::optional<std::int64_t> clock_at_start_s() const { return clock_at_start_s_; }
    /// There is no memory for the task of this name, from one moment to another.
    void refuse_task(const std::string& name, double from_ms = 0, double to_ms = 1e12) {
        refused_task_ = name;
        refused_from_ms_ = from_ms;
        refused_to_ms_ = to_ms;
    }
    [[nodiscard]] bool refuses_task(const std::string& name, double now_ms) const {
        return refused_task_ == name && now_ms >= refused_from_ms_ && now_ms < refused_to_ms_;
    }
    /// The task of this name starts and never does its work.
    void hang_task(const std::string& name) { hanging_task_ = name; }
    [[nodiscard]] bool hangs_task(const std::string& name) const { return hanging_task_ == name; }
    [[nodiscard]] bool panel_works() const { return panel_works_; }
    /// The function of this name fails, always or only at its first call.
    void break_flash(FlashFault fault, bool only_once = false) {
        flash_fault_ = fault;
        flash_fails_once_ = only_once;
    }
    /// The network library cannot be started.
    void break_network() { network_works_ = false; }
    [[nodiscard]] bool network_works() const { return network_works_; }
    /// The start of the network library never comes back, or it ends in a crash: the task that calls it ends there.
    enum class NetworkStart : std::uint8_t { Returns, Hangs, Crashes };
    void set_network_start(NetworkStart start) { network_start_ = start; }
    [[nodiscard]] NetworkStart network_start() const { return network_start_; }
    [[nodiscard]] WifiRadio& wifi() { return wifi_; }
    /// What the MQTT client reports. The simulation has none, so nothing changes by itself.
    [[nodiscard]] network::MqttStatus& mqtt() { return mqtt_; }
    /// What comes from the network: called by the task for MQTT every time it works, not by the main loop.
    using Visitor = std::function<void(network::Unit&)>;
    void set_visitor(Visitor visitor) { visitor_ = std::move(visitor); }
    [[nodiscard]] const Visitor& visitor() const { return visitor_; }
    /// The boot loader of the STM32 knows only the short command for erasing.
    void set_short_erase() { boot_loader_.set_short_erase(); }
    /// It takes no command.
    void refuse_stm32_commands() { boot_loader_.refuse_commands(); }
    /// This byte of its flash stays erased, but it does not say so.
    void wear_out_stm32(std::size_t cell) { boot_loader_.wear_out(cell); }
    /// The boiler knows this data ID and answers a read with this value.
    void set_boiler_value(std::uint8_t id, std::uint16_t value) { boiler_values_[id] = value; }
    /// The boiler keeps what is written to this data ID and answers a read with it.
    void keep_written_value(std::uint8_t id) { kept_ids_.insert(id); }
    /// The same, but only while the thermostat asks for heating.
    void set_boiler_value_while_heating(std::uint8_t id, std::uint16_t value) { values_while_heating_[id] = value; }
    /// Time from a question to the boiler's answer.
    void set_boiler_delay_ms(double milliseconds) { boiler_delay_ms_ = milliseconds; }
    /// The start of the UART comes later by this much, as if the parts before it took longer.
    void set_start_delay_ms(std::uint32_t milliseconds) { start_delay_ms_ = milliseconds; }
    [[nodiscard]] std::uint32_t start_delay_ms() const { return start_delay_ms_; }
    /// Words that the firmware has sent to the boiler, in this order.
    [[nodiscard]] const std::vector<std::uint32_t>& words() const { return words_; }

    /// The program in the STM32 from now on until the next one is written.
    [[nodiscard]] const Bytes& stm32_program() const { return boot_loader_.flash(); }

    /// What is in the flash storage under a name such as `ot-thermostat`.
    using Namespace = std::map<std::string, FlashEntry>;
    [[nodiscard]] Namespace& flash_namespace(const std::string& name) { return flash_[name]; }

    [[nodiscard]] BluetoothRadio& radio() { return radio_; }
    [[nodiscard]] ConsoleText& console() { return console_; }

    // For the simulated functions
    [[nodiscard]] bool flash_fails(FlashFault now);
    /// All of `nvs`. Also ends its fault.
    void erase_flash_storage();
    /// All of `nvs1`, and its fault.
    void erase_own_area();
    [[nodiscard]] std::uint32_t open_flash_namespace(const std::string& name);
    /// Handles begin with 1, as in ESP-IDF: 0 is that of a namespace that could not be opened.
    [[nodiscard]] bool is_flash_handle(std::uint32_t handle) const { return handle > 0 && handle <= handles_.size(); }
    [[nodiscard]] const std::string& flash_namespace_name(std::uint32_t handle) const {
        return handles_.at(handle - 1);
    }
    [[nodiscard]] Namespace& flash_namespace(std::uint32_t handle) { return flash_[handles_.at(handle - 1)]; }
    void set_pin(int gpio, bool high);
    /// GPIO 11 and 12 belong either to the UART or to the panel's commands. What the other one sends then is lost.
    void connect_uart(bool connected) { uart_connected_ = connected; }
    /// The driver takes no byte before this time.
    void block_uart_until(double milliseconds) { uart_blocked_until_ms_ = milliseconds; }
    [[nodiscard]] bool uart_is_blocked() const { return kernel_.now_ms() < uart_blocked_until_ms_; }
    [[nodiscard]] bool uart_connected() const { return uart_connected_; }
    [[nodiscard]] Kernel& kernel() { return kernel_; }
    [[nodiscard]] I2cChip* chip(std::uint16_t address);
    void set_edge_handler(std::function<void()> handler) { edge_handler_ = std::move(handler); }
    void stm32_receives(std::span<const std::uint8_t> frame);
    [[nodiscard]] Bytes& uart_buffer() { return uart_buffer_; }
    /// What the panel shows: 480 lines of 480 pixels of 16 bits, high byte first, as in the memory of the ESP32.
    [[nodiscard]] Bytes& picture() { return picture_; }
    static constexpr std::size_t kPictureRowBytes = 960;

private:
    [[nodiscard]] std::uint32_t answer_of_boiler(std::uint32_t question);
    void report_sensors();
    void stm32_sends(double after_ms, Bytes frame);
    void arrive(const Bytes& frame);
    [[nodiscard]] bool stm32_is_silent() const;

    Kernel& kernel_;
    BluetoothRadio radio_{kernel_};
    ConsoleText console_;
    WifiRadio& wifi_;
    network::MqttStatus mqtt_;
    Visitor visitor_;
    std::map<std::uint16_t, std::unique_ptr<I2cChip>> chips_;
    std::function<void()> edge_handler_;
    Bytes uart_buffer_;
    std::size_t uart_buffer_bytes_ = 0;
    std::optional<double> stm32_hangs_after_ms_;
    double stm32_started_ms_ = -1'000.0;  // long before the ESP32
    Bytes picture_ = Bytes(kPictureRowBytes * 480);
    std::vector<std::uint32_t> words_;
    std::map<std::string, Namespace> flash_;
    std::vector<std::string> handles_;
    /// The boiler of the recordings: these data IDs, no other.
    std::map<std::uint8_t, std::uint16_t> boiler_values_{
        {0, 0x0000},  {3, 0x0100},  {5, 0x0000},   {6, 0x0303},   {15, 0x1814}, {17, 0x0000},
        {18, 0x0180}, {25, 0x2D00}, {26, 0x3000},  {28, 0x2600},  {48, 0x3C23}, {49, 0x501E},
        {56, 0x3C00}, {57, 0x4600}, {125, 0x0202}, {127, 0x0101},
    };
    std::set<std::uint8_t> kept_ids_;
    std::map<std::uint8_t, std::uint16_t> values_while_heating_;
    bool heating_is_asked_ = false;
    bool stm32_answers_ = true;
    bool boiler_answers_ = true;
    unsigned missed_words_ = 0;
    bool sensors_report_ = true;
    bool uart_connected_ = false;
    double uart_blocked_until_ms_ = 0.0;
    double boiler_delay_ms_ = 100.0;
    double i2c_breaks_ms_ = std::numeric_limits<double>::infinity();
    bool i2c_hangs_ = false;
    bool panel_works_ = true;
    std::optional<std::int64_t> clock_at_start_s_;
    std::string refused_task_;
    double refused_from_ms_ = 0;
    double refused_to_ms_ = 0;
    std::string hanging_task_;
    FlashFault flash_fault_ = FlashFault::None;
    bool flash_fails_once_ = false;
    bool network_works_ = true;
    NetworkStart network_start_ = NetworkStart::Returns;
    std::uint32_t start_delay_ms_ = 0;
    bool boot_select_high_ = false;
    bool runs_boot_loader_ = false;
    unsigned stm32_resets_ = 0;  // what it wanted to send before a reset never comes
    StmBootLoader boot_loader_;
    bool new_version_ = false;
    std::optional<LastRun> last_run_;
    bool reset_reason_asked_ = false;
    bool web_answers_ = false;
    network::Unit* unit_ = nullptr;
    std::optional<Browser> browser_;
    bool vendors_in_other_slot_ = false;
    double other_slot_breaks_ms_ = 1e12;
};

}  // namespace ot3::sim
