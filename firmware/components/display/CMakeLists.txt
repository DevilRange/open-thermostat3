# Joins the pages (screen), LVGL and the panel with its touch controller (board).
file(GLOB sources "${CMAKE_CURRENT_LIST_DIR}/src/*.cpp")
idf_component_register(SRCS ${sources} INCLUDE_DIRS "include" REQUIRES board screen lvgl)
target_compile_options(${COMPONENT_LIB} PRIVATE -std=gnu++20 -ffp-contract=off -Wall -Wextra -Werror=missing-field-initializers -Wshadow -Wconversion)
