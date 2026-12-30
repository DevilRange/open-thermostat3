# Drivers for the parts on the board (specs/05e-hardware-sequences.md). The PC builds the same files in tests/device/ with simulated ESP-IDF functions.
file(GLOB sources "${CMAKE_CURRENT_LIST_DIR}/src/*.cpp")
idf_component_register(SRCS ${sources} INCLUDE_DIRS "include" PRIV_INCLUDE_DIRS "src"
    REQUIRES core driver esp_pm freertos LovyanGFX PRIV_REQUIRES esp_timer hal soc)
idf_component_get_property(library LovyanGFX COMPONENT_LIB)
set_target_properties(${library} PROPERTIES SYSTEM ON)   # no warnings about its headers
target_compile_options(${COMPONENT_LIB} PRIVATE -std=gnu++20 -ffp-contract=off -Wall -Wextra -Werror=missing-field-initializers -Wshadow -Wconversion)
