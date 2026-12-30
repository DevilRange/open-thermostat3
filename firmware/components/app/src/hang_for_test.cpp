#include "hang_for_test.h"

#include <esp_log.h>
#include <esp_system.h>

#include <atomic>

namespace ot3::app {

#ifdef OT3_TEST_HANGING_DISPLAY

BaseType_t core_for_test(BaseType_t /*usual*/) {
    return esp_reset_reason() == ESP_RST_SW ? 1 : 0;
}

void hang_for_test() {
    if (esp_reset_reason() == ESP_RST_TASK_WDT) {
        return;
    }
    // firmware/size_report.py looks for the first two words in the finished image.
    ESP_LOGW("start", "TEST BUILD, not for use: the display task hangs on core %d", static_cast<int>(xPortGetCoreID()));
    static std::atomic<bool> hangs = true;
    while (hangs) {
    }
}

#else

BaseType_t core_for_test(BaseType_t usual) {
    return usual;
}

// EMPTY(on purpose): only the image for this test hangs.
void hang_for_test() {}

#endif

}  // namespace ot3::app
