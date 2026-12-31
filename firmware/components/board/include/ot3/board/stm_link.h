#pragma once

#include <freertos/FreeRTOS.h>

#include <atomic>
#include <cstdint>
#include <optional>
#include <span>

#include "ot3/board/awake_lock.h"
#include "ot3/board/lock.h"
#include "ot3/board/open_answer.h"
#include "ot3/stm_rx_lock.h"

namespace ot3::board {

/// The UART to the STM32, which speaks OpenTherm with the boiler (specs/05e, section 6). It moves bytes; frames are
/// made and read in core/. Its two pins also carry the commands of the panel, therefore lines(): whoever uses the pins
/// has this lock (docs/design-decisions.md, 23).
class StmLink : private Pinned {
public:
    /// Which faults of the original are corrected.
    struct Corrections {
        bool wrap_safe_timers = true;
        /// In light sleep the start mode of the STM32 stays low and its reset released. In the original both lines
        /// float then: an STM32 that restarts in that moment can stay in its boot loader (F13, part 1).
        bool control_lines_in_sleep = true;
    };

    explicit StmLink(const Corrections& corrections)
        : receive_lock_(corrections.wrap_safe_timers), control_lines_in_sleep_(corrections.control_lines_in_sleep) {}

    /// GPIO 11 and 12. For the panel, for an update of the STM32, and for a restart, which must not fall into one.
    [[nodiscard]] Lock& lines() { return lines_; }
    /// The receiving side of the driver. An update has it as long as the driver is another one.
    [[nodiscard]] Lock& receiver() { return receiver_; }

    /// After the interrupt service of the pins is there and before power management is switched on. Waits until the
    /// panel has its commands.
    void start();
    /// When start() released the reset of the STM32, as board::now_ms(). From any task; nothing before that.
    [[nodiscard]] std::optional<std::uint32_t> released_ms() const;

    /// How often the program of the STM32 was started since our own start: after an update and by restart_program().
    /// From any task. Whoever wants to know something of the program asks again when this has changed.
    [[nodiscard]] std::uint32_t program_starts() const { return program_starts_; }

    /// From any task. Waits for the last byte, normally below 1 ms, or up to 120 ms more while the display wakes. False
    /// if it was not sent, during an update of the STM32, or if the driver did not take all of it.
    [[nodiscard]] bool send(std::span<const std::uint8_t> frame);
    /// The same for a question to the boiler, which then owes an answer.
    [[nodiscard]] bool ask_boiler(std::span<const std::uint8_t> frame);
    /// The STM32 has reported the end of that question. `by_boiler`: the boiler has answered.
    void take_note_of_answer(bool by_boiler);
    /// Whether an answer would be lost if the panel got commands now. To be asked while having lines().
    [[nodiscard]] bool answer_is_due();

    /// To be called in every pass of the main loop: what has arrived since the last time, at most the size of `buffer`.
    [[nodiscard]] std::span<const std::uint8_t> receive(std::span<std::uint8_t> buffer);

    /// Stops the program of the STM32 and starts its boot loader (specs/05e, section 6). The caller has lines() and
    /// receiver() until after leave_boot_loader(), so send() and receive() do nothing.
    void enter_boot_loader();
    /// Starts the program of the STM32 and goes back to normal traffic.
    void leave_boot_loader();
    [[nodiscard]] bool is_in_boot_loader() const { return in_boot_loader_; }
    /// A pulse on the reset line of the STM32, with the calls at the end of an update; its boot loader is not started.
    /// Takes 650 ms. False without any effect if somebody else has lines() or receiver().
    [[nodiscard]] bool restart_program();
    /// Bytes to and from the boot loader. Waits until `answer` is full, at most 5 s; returns the part that has come.
    static void write_to_boot_loader(std::span<const std::uint8_t> bytes);
    [[nodiscard]] static std::span<const std::uint8_t> read_from_boot_loader(std::span<std::uint8_t> answer);

private:
    static constexpr int kEdgesToWakeUp = 3;

    std::uint32_t released_ms_ = 0;  // written once, before is_released_
    std::atomic<bool> is_released_ = false;
    std::atomic<std::uint32_t> program_starts_ = 0;  // written only by the one who has lines_

    static void on_falling_edge(void* self);
    void configure_uart() const;
    void configure_for_boot_loader() const;
    /// Light sleep changes neither level nor direction of the lines to the STM32.
    void keep_lines_in_sleep() const;
    static void configure_control_pins();
    void start_program();
    void configure_wake_up();
    void follow(link::LockAction action);
    [[nodiscard]] bool write(std::span<const std::uint8_t> frame);

    Lock lines_;
    Lock receiver_;
    AwakeLock sending_;
    AwakeLock receiving_;
    link::ReceiveLock receive_lock_;  // also used by the interrupt, therefore only inside of receive_guard_
    portMUX_TYPE receive_guard_ = portMUX_INITIALIZER_UNLOCKED;
    OpenAnswer open_answer_;  // two tasks use it, therefore only inside of answer_guard_
    portMUX_TYPE answer_guard_ = portMUX_INITIALIZER_UNLOCKED;
    std::atomic<bool> in_boot_loader_ = false;
    bool control_lines_in_sleep_;
};

}  // namespace ot3::board
