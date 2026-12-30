// Puts AnswerGate between NimBLE and the radio. The linker leads two calls inside the library to here
// (CMakeLists.txt), so ESP-IDF itself stays as it is.
#include <nimble/transport.h>

#include <cstddef>
#include <cstdint>
#include <span>

#include "answer_gate.h"
#include "ot3/board/time.h"

// The names in quotes are those that the linker asks for: __real_ is NimBLE's own function.
extern "C" {
int send_command(std::uint16_t command, const void* values, std::uint8_t size) asm("__real_ble_hs_hci_cmd_send_buf");
int take_event(void* event) asm("__real_ble_transport_to_hs_evt_impl");
int send_through_gate(std::uint16_t command, const void* values,
                      std::uint8_t size) asm("__wrap_ble_hs_hci_cmd_send_buf");
int take_through_gate(void* event) asm("__wrap_ble_transport_to_hs_evt_impl");
}

namespace {

ot3::bluetooth::AnswerGate& gate() {
    static constinit ot3::bluetooth::AnswerGate instance;
    return instance;
}

}  // namespace

int send_through_gate(std::uint16_t command, const void* values, std::uint8_t size) {
    gate().sent(command, ot3::board::now_ms());
    const int result = send_command(command, values, size);
    if (result != 0) {
        gate().not_sent();
    }
    return result;
}

/// The event is ours until NimBLE has it.
int take_through_gate(void* event) {
    const auto* bytes = static_cast<const std::uint8_t*>(event);
    constexpr std::size_t kHeadBytes = 2;  // the kind, and the length of what follows
    const std::size_t size = kHeadBytes + std::span(bytes, kHeadBytes)[1];
    if (!gate().lets_through({bytes, size}, ot3::board::now_ms())) {
        ble_transport_free(event);
        return 0;
    }
    return take_event(event);
}
