# Host build of the portable core and its tests. The device build is in firmware/.
cmake_minimum_required(VERSION 3.22)
project(open_thermostat3 CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES AND NOT CMAKE_CROSSCOMPILING)   # optimised, because some tests take much longer without; for the device check.sh gives all options
    set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "Debug, Release, RelWithDebInfo or MinSizeRel" FORCE)
endif()

# For ctest, which starts every program in the main folder of the source, as tools/check/check.sh does.
enable_testing()
function(ot3_test program)   # PROGRAM [ARGUMENT...]
    add_test(NAME ${program} COMMAND ${program} ${ARGN} WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})
endfunction()

# contract=off: a multiply and an add are fused only where the code says std::fma, as in the original (specs/01, Arithmetic).
add_library(ot3_flags INTERFACE)
target_compile_options(ot3_flags INTERFACE
    -ffp-contract=off -Wall -Wextra -Wpedantic -Werror
    -Wconversion -Wsign-conversion -Wdouble-promotion -Wshadow -Wold-style-cast -Wcast-align -Wcast-qual
    -Wformat=2 -Wimplicit-fallthrough -Wnon-virtual-dtor -Woverloaded-virtual -Wundef -Wvla)
target_compile_definitions(ot3_flags INTERFACE _GLIBCXX_ASSERTIONS)
# In the tests a local variable that nobody has set gets a wrong value instead of whatever is there, so that a test that reads it fails. In core/ and
# firmware/ clang-tidy finds such variables; it does not read tests/. Not there: the filling takes stack, and the limit of core/ counts it.
target_compile_options(ot3_flags INTERFACE $<$<STREQUAL:$<TARGET_PROPERTY:TYPE>,EXECUTABLE>:-ftrivial-auto-var-init=pattern>)

file(GLOB core_sources CONFIGURE_DEPENDS core/src/*.cpp core/src/update/*.cpp)
add_library(core STATIC ${core_sources})
target_include_directories(core PUBLIC core/include)
target_link_libraries(core PRIVATE ot3_flags)
target_compile_options(core PRIVATE -fno-exceptions -fno-rtti
    $<$<CXX_COMPILER_ID:GNU>:-Wstack-usage=512 -Wduplicated-cond -Wduplicated-branches -Wlogical-op>)

file(GLOB test_sources CONFIGURE_DEPENDS tests/unit/*.cpp)
add_executable(unit_tests ${test_sources})
target_include_directories(unit_tests PRIVATE tests/support)
target_include_directories(unit_tests SYSTEM PRIVATE third_party)
target_link_libraries(unit_tests PRIVATE core ot3_flags)
ot3_test(unit_tests)

# One program per folder in tests/parity/: compares core/ with the recorded behaviour of the original in specs/vectors/, read at run time.
# check.sh runs every program in build/.../parity/.
file(GLOB parity_folders CONFIGURE_DEPENDS LIST_DIRECTORIES true tests/parity/*)
foreach(folder ${parity_folders})
    get_filename_component(area ${folder} NAME)
    file(GLOB parity_sources CONFIGURE_DEPENDS ${folder}/*.cpp)
    add_executable(parity_${area} ${parity_sources} tests/unit/main.cpp)
    set_target_properties(parity_${area} PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/parity)
    target_include_directories(parity_${area} PRIVATE tests/support)
    target_include_directories(parity_${area} SYSTEM PRIVATE third_party)
    target_compile_definitions(parity_${area} PRIVATE OT3_VECTOR_DIR="${CMAKE_SOURCE_DIR}/specs/vectors")
    target_link_libraries(parity_${area} PRIVATE core ot3_flags)
    ot3_test(parity_${area})
endforeach()

# Web requests without ESP-IDF (firmware/components/network/requests).
add_subdirectory(tests/network)

# The simulated house (decision 0006). system_tests runs in the gate, system_long is started by hand.
if(EXISTS ${CMAKE_SOURCE_DIR}/tests/system)
    file(GLOB system_sources CONFIGURE_DEPENDS tests/system/*.cpp)
    add_library(system_simulation STATIC ${system_sources})
    target_include_directories(system_simulation PUBLIC tests/system)
    target_link_libraries(system_simulation PUBLIC core PRIVATE ot3_flags)
    file(GLOB system_test_sources CONFIGURE_DEPENDS tests/system/cases/*.cpp)
    add_executable(system_tests ${system_test_sources})
    target_include_directories(system_tests SYSTEM PRIVATE third_party)
    target_compile_definitions(system_tests PRIVATE OT3_SCENARIOS="${CMAKE_SOURCE_DIR}/tests/system/scenarios")
    target_link_libraries(system_tests PRIVATE system_simulation ot3_flags)
    ot3_test(system_tests)
    add_executable(system_long tests/system/long/main.cpp)
    target_link_libraries(system_long PRIVATE system_simulation ot3_flags)
    add_executable(system_lost_values tests/system/long/lost_values.cpp)
    target_link_libraries(system_lost_values PRIVATE system_simulation ot3_flags)
endif()

# The update from a file on ESP-IDF's own code.
add_subdirectory(tests/update)

# One libFuzzer program per file in tests/fuzz/ (clang only).
option(OT3_FUZZ "Build the fuzz targets" OFF)
if(OT3_FUZZ)
    file(GLOB fuzz_sources CONFIGURE_DEPENDS tests/fuzz/*.cpp)
    foreach(source ${fuzz_sources})
        get_filename_component(name ${source} NAME_WE)
        add_executable(${name} ${source})
        target_include_directories(${name} PRIVATE tests/support)
        target_link_libraries(${name} PRIVATE core ot3_flags)
        target_link_options(${name} PRIVATE -fsanitize=fuzzer)
    endforeach()
    foreach(name web_requests_fuzz setup_portal_fuzz)
        target_include_directories(${name} PRIVATE tests/network)
        target_link_libraries(${name} PRIVATE network_requests)
    endforeach()
endif()

# The touchscreen interface with LVGL, drawn on the PC.
option(OT3_SCREEN "Build the screen and its tests" OFF)
if(OT3_SCREEN)
    add_subdirectory(tests/screen)
    add_subdirectory(tests/device)
endif()

# The thermostat for the test with a real Home Assistant (tests/homeassistant/README.md). Only built when it is asked for.
add_executable(ha_thermostat EXCLUDE_FROM_ALL tests/homeassistant/thermostat.cpp)
target_include_directories(ha_thermostat PRIVATE tests/support)
target_link_libraries(ha_thermostat PRIVATE core ot3_flags)
