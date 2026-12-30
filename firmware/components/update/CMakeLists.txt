# Update of the ESP32 from a file (docs/features/F08-update-from-file.md): the logic from core/ on ESP-IDF's functions for the two slots.
# tests/update/ builds idf_slots.cpp with ESP-IDF's own code on a simulated flash.
if(NOT CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE AND NOT CMAKE_BUILD_EARLY_EXPANSION)
    message(FATAL_ERROR "CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE is off: a version that does not work would never be left")
endif()
file(GLOB sources "${CMAKE_CURRENT_LIST_DIR}/src/*.cpp")
idf_component_register(SRCS ${sources} INCLUDE_DIRS "include" PRIV_INCLUDE_DIRS "src" REQUIRES board core
    PRIV_REQUIRES app_update bootloader_support efuse esp_http_server esp_netif esp_partition esp_system hal lwip)
target_compile_options(${COMPONENT_LIB} PRIVATE -std=gnu++20 -Wall -Wextra -Werror=missing-field-initializers -Wshadow -Wconversion)
