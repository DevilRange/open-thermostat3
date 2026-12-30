set(app "${CMAKE_CURRENT_LIST_DIR}/../../../../firmware/components/app/src")
idf_component_register(SRCS "main.cpp" "browser.cpp" "${app}/nvs_storage.cpp" "${app}/own_area.cpp" PRIV_INCLUDE_DIRS "${app}"
    PRIV_REQUIRES board core update app_update esp_app_format esp_eth esp_event esp_netif esp_partition esp_psram esp_system espcoredump lwip nvs_flash)
target_compile_options(${COMPONENT_LIB} PRIVATE -std=gnu++20 -Wall -Wextra -Wshadow -Wconversion)
# main.cpp takes the place of two things in the emulator only: the end of the PLL's calibration, which it does not know and for which ESP-IDF 5.5.7 waits at the start,
# and board::now_ms(), because its clock does not begin anew with a restart.
target_link_options(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=rtc_clk_bbpll_add_consumer" "-Wl,--wrap=rtc_clk_bbpll_remove_consumer"
    "-Wl,--wrap=_ZN3ot35board6now_msEv")
