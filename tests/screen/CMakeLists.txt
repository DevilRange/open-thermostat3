# The screen (firmware/components/screen) on the PC: LVGL, the page code, its tests and the program that draws the states of
# specs/vectors/05d-pages.json. Switched on by OT3_SCREEN, so that builds of core/ alone do not compile LVGL.
set(OT3_SCREEN_ASSETS_DIR "${PROJECT_SOURCE_DIR}/firmware/components/screen/assets" CACHE PATH
    "Icons and digits: the free ones (default) or a folder of your own with files of the same names")

# LVGL is C. Same compiler family and flags as the C++ code, otherwise the sanitizers do not fit together.
if(NOT CMAKE_C_COMPILER)
    string(REGEX REPLACE "clang[+][+]" "clang" c_compiler "${CMAKE_CXX_COMPILER}")
    string(REGEX REPLACE "g[+][+]" "gcc" c_compiler "${c_compiler}")
    string(REGEX REPLACE "c[+][+]" "cc" c_compiler "${c_compiler}")
    set(CMAKE_C_COMPILER "${c_compiler}")
endif()
enable_language(C)
set(CMAKE_C_FLAGS "${CMAKE_CXX_FLAGS}")

file(GLOB_RECURSE lvgl_sources CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/third_party/lvgl/src/*.c")
add_library(lvgl STATIC ${lvgl_sources})
target_include_directories(lvgl SYSTEM PUBLIC "${PROJECT_SOURCE_DIR}/third_party/lvgl" "${PROJECT_SOURCE_DIR}/third_party/lvgl_config")
# LVGL calls its drawing masks through a general function type. Harmless with every ABI in use, but clang's check of function types,
# which gcc does not have, stops there. All other checks stay on for LVGL, all of them for our code.
target_compile_options(lvgl PRIVATE -w $<$<C_COMPILER_ID:Clang>:-fno-sanitize=function>)

include("${OT3_SCREEN_ASSETS_DIR}/sources.cmake")
list(FILTER OT3_SCREEN_ASSETS EXCLUDE REGEX "/ot3_text_")   # the text fonts are LVGL's own in both variants
set(screen_fonts "${PROJECT_SOURCE_DIR}/firmware/components/screen/fonts")
add_library(screen_assets STATIC ${OT3_SCREEN_ASSETS} "${screen_fonts}/ot3_font4.c")
target_include_directories(screen_assets SYSTEM PUBLIC "${OT3_SCREEN_ASSETS_DIR}" "${screen_fonts}")
target_link_libraries(screen_assets PUBLIC lvgl)

file(GLOB screen_sources CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/firmware/components/screen/src/*.cpp")
add_library(screen STATIC ${screen_sources})
target_include_directories(screen PUBLIC "${PROJECT_SOURCE_DIR}/firmware/components/screen/include")
target_link_libraries(screen PUBLIC screen_assets PRIVATE ot3_flags)
target_compile_options(screen PRIVATE -fno-exceptions -fno-rtti)

# Without run-time type information, as the screen itself: a program with it asks for that of the screen's classes.
add_executable(screen_tests main.cpp line_text_test.cpp status_line_test.cpp heating_page_test.cpp
               heating_target_test.cpp burner_pause_test.cpp water_page_test.cpp menu_test.cpp
               sensor_page_test.cpp sensor_list_test.cpp display_page_test.cpp schedule_page_test.cpp screen_test.cpp
               wifi_page_test.cpp wifi_result_test.cpp wifi_refusal_test.cpp system_info_test.cpp reset_page_test.cpp corrections_test.cpp
               panel.cpp simulator.cpp)
target_include_directories(screen_tests SYSTEM PRIVATE "${PROJECT_SOURCE_DIR}/third_party")
target_link_libraries(screen_tests PRIVATE screen ot3_flags)
ot3_test(screen_tests)
target_compile_options(screen_tests PRIVATE -fno-rtti)
target_compile_definitions(screen_tests PRIVATE PROGMEM=)   # for the original's font, which is written for Arduino

add_executable(screen_states states_main.cpp simulator.cpp json.cpp stored_week.cpp thermostat.cpp elements.cpp element_check.cpp style_check.cpp png.cpp)
target_link_libraries(screen_states PRIVATE screen core ot3_flags)   # core: the rules that the application uses, too
ot3_test(screen_states specs/vectors/05d-pages.json --details)
target_compile_options(screen_states PRIVATE -fno-rtti)
