# The touchscreen interface. The PC builds the same files in tests/screen/.
# OT3_SCREEN_ASSETS_DIR: icons and digits, the free ones or a folder of your own with files of the same names.
if(DEFINED ENV{OT3_SCREEN_ASSETS_DIR})
    set(assets "$ENV{OT3_SCREEN_ASSETS_DIR}")
else()
    set(assets "${CMAKE_CURRENT_LIST_DIR}/assets")
endif()
include("${assets}/sources.cmake")
list(FILTER OT3_SCREEN_ASSETS EXCLUDE REGEX "/ot3_text_")
file(GLOB sources "${CMAKE_CURRENT_LIST_DIR}/src/*.cpp")
idf_component_register(SRCS ${sources} ${OT3_SCREEN_ASSETS} "fonts/ot3_font4.c" INCLUDE_DIRS "include" PRIV_INCLUDE_DIRS "${assets}" "fonts" REQUIRES lvgl)
target_compile_options(${COMPONENT_LIB} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-std=gnu++20 -Wall -Wextra -Werror=missing-field-initializers -Wshadow -Wconversion>)
