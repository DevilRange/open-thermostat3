# The application: start order, tasks and main loop (specs/05a, sections 4 and 5; specs/05e, sections 3 and 12).
file(GLOB sources "${CMAKE_CURRENT_LIST_DIR}/src/*.cpp")
idf_component_register(SRCS ${sources} INCLUDE_DIRS "include" PRIV_INCLUDE_DIRS "src" REQUIRES board bluetooth core display network update
    PRIV_REQUIRES app_update driver esp_app_format esp_netif esp_pm esp_system espcoredump lwip nvs_flash)
target_compile_options(${COMPONENT_LIB} PRIVATE -std=gnu++20 -ffp-contract=off -Wall -Wextra -Werror=missing-field-initializers -Wshadow -Wconversion)
if(OT3_TEST_HANGING_DISPLAY)  # firmware/build.sh hanging-display
    target_compile_definitions(${COMPONENT_LIB} PRIVATE OT3_TEST_HANGING_DISPLAY)
endif()
