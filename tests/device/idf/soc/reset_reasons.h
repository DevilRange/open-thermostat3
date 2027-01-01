#pragma once
enum soc_reset_reason_t {
    RESET_REASON_CHIP_POWER_ON = 1,
    RESET_REASON_CORE_RTC_WDT = 9,
    RESET_REASON_SYS_RTC_WDT = 16
};
