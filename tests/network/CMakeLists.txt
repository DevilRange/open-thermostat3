# The part of the network (firmware/components/network) that needs no ESP-IDF, on the PC: what a request means and what it answers.
file(GLOB request_sources CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/firmware/components/network/requests/*.cpp"
     "${PROJECT_SOURCE_DIR}/firmware/components/network/wifi/*.cpp" "${PROJECT_SOURCE_DIR}/firmware/components/network/mqtt/*.cpp"
     "${PROJECT_SOURCE_DIR}/firmware/components/network/weather/*.cpp")
add_library(network_requests STATIC ${request_sources})
target_include_directories(network_requests PUBLIC "${PROJECT_SOURCE_DIR}/firmware/components/network/include"
                           "${PROJECT_SOURCE_DIR}/firmware/components/network/requests" "${PROJECT_SOURCE_DIR}/firmware/components/network/wifi"
                           "${PROJECT_SOURCE_DIR}/firmware/components/network/mqtt" "${PROJECT_SOURCE_DIR}/firmware/components/network/weather")
target_link_libraries(network_requests PUBLIC core PRIVATE ot3_flags)
target_compile_options(network_requests PRIVATE -fno-exceptions -fno-rtti)
# The sanitizers put spare room around every array, up to 1.2 KB in a function that needs 150 bytes, so the limit counts without them.
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND NOT CMAKE_CXX_FLAGS MATCHES "-fsanitize")
    target_compile_options(network_requests PRIVATE -Wstack-usage=512)
endif()

# Web server, Wi-Fi and MQTT on ESP-IDF, against the declarations in tests/device/idf: no program has it, but compilers and clang-tidy read it. It runs in the emulator.
find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(network "${PROJECT_SOURCE_DIR}/firmware/components/network")
set(packed "${CMAKE_CURRENT_BINARY_DIR}/packed")
add_custom_command(OUTPUT "${packed}/page_table.inc" COMMAND ${Python3_EXECUTABLE} -I "${network}/pack_pages.py" "${PROJECT_SOURCE_DIR}/firmware/web" test "${packed}"
                   DEPENDS "${network}/pack_pages.py" VERBATIM)
file(GLOB server_sources CONFIGURE_DEPENDS "${network}/server/*.cpp" "${network}/services/*.cpp" "${network}/radio/*.cpp" "${network}/emulator/*.cpp"
     "${network}/mqtt/device/*.cpp")
add_library(network_server OBJECT ${server_sources} "${packed}/page_table.inc")
target_include_directories(network_server PRIVATE "${network}/server" "${network}/src" "${network}/mqtt/device" "${PROJECT_SOURCE_DIR}/firmware/components/board/include" "${packed}")
target_include_directories(network_server SYSTEM PRIVATE "${PROJECT_SOURCE_DIR}/tests/device/idf")
target_link_libraries(network_server PRIVATE network_requests ot3_flags)
target_compile_options(network_server PRIVATE -fno-exceptions -fno-rtti)

file(GLOB network_test_sources CONFIGURE_DEPENDS *.cpp)
add_executable(network_tests ${network_test_sources} "${network}/server/web_exchange.cpp" "${network}/server/web_server.cpp"
               "${network}/server/web_crypto.cpp" "${network}/server/web_memory.cpp" "${network}/server/live_feed.cpp" "${network}/radio/wifi_radio.cpp"
               "${network}/mqtt/device/esp_connection.cpp" "${PROJECT_SOURCE_DIR}/tests/unit/main.cpp")
target_include_directories(network_tests PRIVATE "${PROJECT_SOURCE_DIR}/tests/support" "${PROJECT_SOURCE_DIR}/tests/parity/settings")
target_include_directories(network_tests PRIVATE "${network}/server" "${network}/radio" "${network}/mqtt/device"
                           "${PROJECT_SOURCE_DIR}/firmware/components/board/include")
target_include_directories(network_tests SYSTEM PRIVATE "${PROJECT_SOURCE_DIR}/third_party" "${PROJECT_SOURCE_DIR}/tests/device/idf")
target_compile_definitions(network_tests PRIVATE OT3_VECTOR_DIR="${PROJECT_SOURCE_DIR}/specs/vectors")
target_link_libraries(network_tests PRIVATE network_requests ot3_flags)
ot3_test(network_tests)
# A request names only the headers that matter to the test. For the files, not the target: clang lets the last flag win, and those of ot3_flags come later.
set_source_files_properties(${network_test_sources} PROPERTIES COMPILE_OPTIONS "-Wno-missing-field-initializers")
target_compile_options(network_tests PRIVATE -fno-rtti)   # as the application: the sanitizers ask for the type information of its classes
