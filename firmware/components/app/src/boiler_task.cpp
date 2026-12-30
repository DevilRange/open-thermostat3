#include "boiler_task.h"

#include <esp_log.h>

#include <optional>

#include "ot3/board/time.h"
#include "ot3/elapsed.h"
#include "ot3/stm_frame.h"
#include "reserved_memory.h"

namespace ot3::app {
namespace {

constexpr TaskPlan kPlan{.name = "OT", .priority = 3, .core = 1};
constexpr std::uint32_t kFirstPassMs = 500;
constexpr std::uint32_t kStartPollMs = 10;

}  // namespace

void BoilerTask::set_up() {
    queue_ = xQueueCreateStatic(kQueueEntries, sizeof(Entry), queue_memory_.data(), &queue_control_);
    start_task(kPlan, reserved::boiler_task(), [](void* self) { static_cast<BoilerTask*>(self)->run(); }, this);
    ready_ = true;
}

void BoilerTask::hand_over(std::uint32_t now_ms, const link::OpenThermAnswer& answer) {
    const bool by_boiler =
        answer.status == link::answer_status::kSuccess || answer.status == link::answer_status::kInvalid;
    stm_.take_note_of_answer(by_boiler);
    const Entry entry{.arrived_ms = now_ms, .answer = answer};
    static_cast<void>(xQueueSend(queue_, &entry, 0));
}

void BoilerTask::wait_for_stm32() const {
    std::optional<std::uint32_t> released_ms = stm_.released_ms();
    while (!released_ms) {
        board::wait_ms(kStartPollMs);
        released_ms = stm_.released_ms();
    }
    const std::uint32_t passed_ms = elapsed_ms(board::now_ms(), *released_ms);
    if (passed_ms < kFirstPassMs) {
        board::wait_ms(kFirstPassMs - passed_ms);
    }
}

void BoilerTask::run() {
    constexpr unsigned kWordsInLog = 20;  // for bench test B42: gaps while the pages are built
    unsigned words = 0;
    board::wait_ms(kFirstPassMs);
    wait_for_stm32();
    while (true) {
        Entry entry;
        while (xQueueReceive(queue_, &entry, 0) == pdTRUE) {
            work_.take_answer(entry.arrived_ms, entry.answer);
        }
        const BoilerWork::Pass pass = work_.pass(board::now_ms());
        if (pass.send) {
            static_cast<void>(stm_.ask_boiler(link::encode_opentherm_request(pass.word).bytes()));
            if (words < kWordsInLog) {
                ESP_LOGI("OT", "word %u to the boiler", ++words);
            }
        }
        board::wait_ms(pass.sleep_ms);
    }
}

}  // namespace ot3::app
