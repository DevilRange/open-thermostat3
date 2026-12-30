# The device application (firmware/) on the PC: the same source files, with simulated ESP-IDF functions, a clock of their own and simulated chips.
# It writes traces of the hardware calls, which tools/hw/compare_traces.py compares with those of the original. Needs the screen (tests/screen/).
file(GLOB device_sources CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/firmware/components/board/src/*.cpp"
     "${PROJECT_SOURCE_DIR}/firmware/components/network/src/*.cpp" "${PROJECT_SOURCE_DIR}/firmware/components/bluetooth/src/*.cpp"
     "${PROJECT_SOURCE_DIR}/firmware/components/network/weather/device/*.cpp"
     "${PROJECT_SOURCE_DIR}/firmware/components/display/src/*.cpp" "${PROJECT_SOURCE_DIR}/firmware/components/app/src/*.cpp"
     "${PROJECT_SOURCE_DIR}/firmware/main/*.cpp")
list(FILTER device_sources EXCLUDE REGEX "/console_port.cpp$")   # reads the real console; sim/console_port.cpp has typed text of the test
add_library(device_application STATIC ${device_sources} "${PROJECT_SOURCE_DIR}/firmware/components/update/src/updater.cpp"
            "${PROJECT_SOURCE_DIR}/firmware/components/update/src/updater_orders.cpp"
            "${PROJECT_SOURCE_DIR}/firmware/components/update/src/updater_reduced.cpp"
            "${PROJECT_SOURCE_DIR}/firmware/components/update/src/http_request.cpp" "${PROJECT_SOURCE_DIR}/firmware/components/update/src/web_requests.cpp")
foreach(component board bluetooth display network app update)
    target_include_directories(device_application PUBLIC "${PROJECT_SOURCE_DIR}/firmware/components/${component}/include"
                               PRIVATE "${PROJECT_SOURCE_DIR}/firmware/components/${component}/src")
endforeach()
target_include_directories(device_application PRIVATE "${PROJECT_SOURCE_DIR}/firmware/components/network/weather/device")
target_include_directories(device_application SYSTEM PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/idf"
                           PRIVATE "${PROJECT_SOURCE_DIR}/tests/update/idf")   # lwip
target_link_libraries(device_application PUBLIC core screen network_requests PRIVATE ot3_flags)
target_compile_options(device_application PRIVATE -fno-exceptions -fno-rtti)

find_package(Threads REQUIRED)
file(GLOB simulation_sources CONFIGURE_DEPENDS sim/*.cpp)
add_library(device_simulation STATIC ${simulation_sources} scenarios.cpp stm32_update.cpp
            "${PROJECT_SOURCE_DIR}/tests/update/requests/web_double.cpp")
target_include_directories(device_simulation PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}" PRIVATE "${PROJECT_SOURCE_DIR}/firmware/components/network/src"
                                                                                         "${PROJECT_SOURCE_DIR}/firmware/components/update/src"
                                                                                         "${PROJECT_SOURCE_DIR}/tests/update/requests")
target_include_directories(device_simulation SYSTEM PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/idf" "${PROJECT_SOURCE_DIR}/tests/update/idf")   # the second for lwip in web_double.cpp
target_link_libraries(device_simulation PUBLIC device_application Threads::Threads PRIVATE ot3_flags)
target_link_options(device_simulation INTERFACE -Wl,--wrap=time)   # sim/clock.cpp
target_link_libraries(device_application PRIVATE device_simulation)   # each calls the other: the application the simulated ESP-IDF, the simulation app_main()

add_executable(device_trace trace_main.cpp)
target_link_libraries(device_trace PRIVATE device_simulation ot3_flags)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_test(NAME device_trace COMMAND ${Python3_EXECUTABLE} -I tests/device/compare.py $<TARGET_FILE:device_trace> WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})   # against the original's
add_executable(device_picture picture_main.cpp)
target_link_libraries(device_picture PRIVATE device_simulation ot3_flags)
set(programs device_simulation device_trace device_picture device_tests)
if(TARGET idf_storage)   # tests/update: without ESP-IDF this program is left out
    add_executable(device_moving moving_main.cpp moving_watch.cpp "${PROJECT_SOURCE_DIR}/tests/support/rom_crc.cpp")   # for tools/hw/moving.py
    target_include_directories(device_moving PRIVATE "${PROJECT_SOURCE_DIR}/firmware/components/app/src")
    include("${PROJECT_SOURCE_DIR}/tests/support/commit.cmake")
    target_link_libraries(device_moving PRIVATE device_simulation commit_of_program ot3_flags)
    add_library(real_area STATIC real_area.cpp)   # apart, because it sees the real headers of ESP-IDF and the others the simulated ones
    target_link_libraries(real_area PRIVATE idf_storage ot3_flags)
    target_link_libraries(device_moving PRIVATE real_area)
    foreach(function set_u8 set_i32 set_u32 set_i64 set_str set_blob erase_key erase_all flash_erase open_from_partition)   # it notes every call that writes or erases
        target_link_options(device_moving PRIVATE "-Wl,--wrap=nvs_${function}")
    endforeach()
    list(APPEND programs device_moving)
endif()

file(GLOB device_test_sources CONFIGURE_DEPENDS cases/*.cpp)
add_executable(device_tests ${device_test_sources})
target_include_directories(device_tests PRIVATE "${PROJECT_SOURCE_DIR}/firmware/components/app/src" "${PROJECT_SOURCE_DIR}/tests/support"
                           "${PROJECT_SOURCE_DIR}/firmware/components/network/weather/device" "${PROJECT_SOURCE_DIR}/firmware/components/update/src"
                           "${PROJECT_SOURCE_DIR}/firmware/components/bluetooth/src")
target_include_directories(device_tests SYSTEM PRIVATE "${PROJECT_SOURCE_DIR}/third_party")
target_compile_definitions(device_tests PRIVATE OT3_THERMOMETERS="${PROJECT_SOURCE_DIR}/tests/data/ble/thermometers.json")
target_link_libraries(device_tests PRIVATE device_simulation ot3_flags)
ot3_test(device_tests)
target_link_options(device_tests PRIVATE   # cases/protection_passes.cpp
    -Wl,--wrap=_ZN3ot37control16BurnerProtection10holds_backERKNS0_14ProtectionPassERKNS0_15ProtectionLevelERNS0_15ProtectionNotesE
    -Wl,--wrap=_ZN3ot37control11BurnerDiary6followERKNS0_14ProtectionPassERKNS0_15ProtectionStateE
    -Wl,--wrap=_ZNK3ot37control11BurnerDiary6reportEv
    -Wl,--wrap=_ZN3ot33app9BurnerLog4passERKNS0_10BoilerPartERNS_7control12BurnerReportE)
# What several tasks share, on real threads. Only useful with -fsanitize=thread (tools/check/check.sh threads); needs exceptions to end its tasks.
set(components "${PROJECT_SOURCE_DIR}/firmware/components")
file(GLOB thread_test_sources CONFIGURE_DEPENDS threads/*.cpp)
add_executable(device_threads EXCLUDE_FROM_ALL ${thread_test_sources} "${components}/app/src/job_desk.cpp" "${components}/app/src/boiler_task.cpp" "${components}/app/src/traffic_log.cpp"
    "${components}/app/src/boiler_part.cpp" "${components}/app/src/hybrid_part.cpp" "${components}/app/src/kept_integral.cpp"
    "${components}/app/src/reserved_memory.cpp" "${components}/board/src/console_port.cpp" "${components}/board/src/stm_link.cpp" "${components}/board/src/open_answer.cpp"
    "${components}/board/src/awake_lock.cpp" "${components}/board/src/gpio_setup.cpp" "${components}/board/src/require.cpp" "${components}/board/src/time.cpp")
target_include_directories(device_threads PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}" "${components}/app/src" "${components}/board/src"
    "${components}/board/include" "${components}/bluetooth/include" "${components}/display/include" "${components}/network/include")
target_include_directories(device_threads SYSTEM PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/idf" "${PROJECT_SOURCE_DIR}/third_party")
target_link_libraries(device_threads PRIVATE core screen Threads::Threads ot3_flags)

# Without type information, as the application: otherwise the sanitizers ask for that of its classes.
foreach(program ${programs})
    target_compile_options(${program} PRIVATE -fno-rtti)
endforeach()
