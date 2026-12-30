# The update from a file on ESP-IDF's own code: esp_ota_ops.c, esp_image_format.c and the bootloader's choice of a slot run here on the PC, on a flash whose
# power can be cut. The files are read from the tool chain, nothing of them is copied. Without the tool chain this folder is left out.
add_executable(update_answer answer_main.cpp)    # a command: what a thermostat would answer to a file
target_link_libraries(update_answer PRIVATE core ot3_flags)

# The requests of the update, against a web server that the test plays. The declarations are those of tests/device/.
set(adapter ${PROJECT_SOURCE_DIR}/firmware/components/update)
file(GLOB request_test_sources CONFIGURE_DEPENDS requests/*.cpp)
add_executable(update_request_tests ${request_test_sources} ${adapter}/src/http_request.cpp ${adapter}/src/web_requests.cpp
               ${PROJECT_SOURCE_DIR}/firmware/components/board/src/console_port.cpp
               ${PROJECT_SOURCE_DIR}/tests/unit/main.cpp)
target_include_directories(update_request_tests PRIVATE ${adapter}/include ${adapter}/src ${PROJECT_SOURCE_DIR}/firmware/components/board/include
                           ${PROJECT_SOURCE_DIR}/tests/support)
target_include_directories(update_request_tests SYSTEM PRIVATE ${PROJECT_SOURCE_DIR}/third_party ${PROJECT_SOURCE_DIR}/tests/device/idf
                           ${CMAKE_CURRENT_SOURCE_DIR}/idf)
target_link_libraries(update_request_tests PRIVATE core ot3_flags)
ot3_test(update_request_tests)

enable_language(C)
find_package(Threads REQUIRED)
execute_process(COMMAND git rev-parse --path-format=absolute --git-common-dir WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}
                OUTPUT_VARIABLE git_folder OUTPUT_STRIP_TRAILING_WHITESPACE)
get_filename_component(main_copy "${git_folder}" DIRECTORY)
set(OT3_IDF "${main_copy}/.toolchain/esp/esp-idf-v5.5.7" CACHE PATH "ESP-IDF of the build for the unit, for the tests of the update")
if(NOT EXISTS ${OT3_IDF}/components/app_update/esp_ota_ops.c)
    message(STATUS "ESP-IDF not found: no tests of the update on its code")
    return()
endif()

set(idf ${OT3_IDF}/components)
add_library(idf_update STATIC ${idf}/app_update/esp_ota_ops.c ${idf}/bootloader_support/src/esp_image_format.c
            ${idf}/bootloader_support/src/bootloader_common_loader.c ${idf}/bootloader_support/src/bootloader_utility.c)
# The loading itself copies to fixed addresses of the chip; sim/unit.cpp does what remains of it.
set_source_files_properties(${idf}/bootloader_support/src/bootloader_utility.c PROPERTIES
                            COMPILE_DEFINITIONS "BOOTLOADER_BUILD=1;bootloader_load_image=load_image_on_pc")
# The bootloader once more, as on units whose bootloader was built without trial starts.
add_library(old_bootloader STATIC ${idf}/bootloader_support/src/bootloader_utility.c)
target_compile_definitions(old_bootloader PRIVATE OT3_OLD_BOOTLOADER=1 BOOTLOADER_BUILD=1 bootloader_load_image=load_image_on_pc
    bootloader_utility_get_selected_boot_partition=old_get_selected_boot_partition bootloader_utility_load_boot_image=old_load_boot_image
    bootloader_utility_load_partition_table=old_load_partition_table bootloader_reset=old_reset bootloader_atexit=old_atexit
    bootloader_debug_buffer=old_debug_buffer bootloader_sha256_hex_to_str=old_hex_to_str
    bootloader_sha256_flash_contents=old_flash_contents
    bootloader_common_read_otadata=old_read_otadata bootloader_common_get_partition_description=old_get_partition_description)
target_compile_options(old_bootloader PRIVATE -std=gnu17 -w -fexceptions)
target_link_libraries(old_bootloader PRIVATE idf_update)
target_include_directories(idf_update BEFORE PUBLIC idf)
target_include_directories(idf_update SYSTEM PUBLIC
    ${idf}/bootloader_support/include ${idf}/bootloader_support/private_include ${idf}/bootloader_support/bootloader_flash/include
    ${idf}/app_update/include ${idf}/esp_app_format/include ${idf}/esp_bootloader_format/include ${idf}/esp_partition/include
    ${idf}/esp_common/include ${idf}/soc/esp32s3/include ${idf}/soc/include ${idf}/soc/esp32s3/register ${idf}/hal/include
    ${idf}/hal/esp32s3/include ${idf}/hal/platform_port/include ${idf}/esp_rom/include ${idf}/esp_rom/esp32s3/include
    ${idf}/esp_rom/esp32s3/include/esp32s3 ${idf}/esp_rom/esp32s3 ${idf}/esp_hw_support/include ${idf}/efuse/include
    ${idf}/efuse/esp32s3/include ${idf}/spi_flash/include ${idf}/esp_system/include)
# Not our code: no warnings. A cut of the power is thrown through it.
target_compile_options(idf_update PRIVATE -std=gnu17 -w -fexceptions)

# The storage of the settings as in the build for the house: ESP-IDF 5.5.7 with Espressif's repair (B166).
# OFF shows that storage_power_cut_test.cpp fails without the repair.
option(OT3_STORAGE_REPAIR "Storage of the settings with Espressif's repair" ON)
set(idf_house ${main_copy}/.toolchain/esp/esp-idf-v5.5.7)
if(OT3_STORAGE_REPAIR)
    set(patch ${PROJECT_SOURCE_DIR}/firmware/patches/nvs_interrupted_update.patch)
    set(nvs ${CMAKE_CURRENT_BINARY_DIR}/nvs_flash)
    execute_process(COMMAND ${PROJECT_SOURCE_DIR}/firmware/patch_idf.sh ${idf_house} nvs_flash ${patch} ${nvs} COMMAND_ERROR_IS_FATAL ANY)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${patch})
else()
    set(nvs ${idf_house}/components/nvs_flash)
endif()
add_library(idf_storage STATIC ${nvs}/src/nvs_storage.cpp ${nvs}/src/nvs_page.cpp ${nvs}/src/nvs_pagemanager.cpp ${nvs}/src/nvs_types.cpp
            ${nvs}/src/nvs_item_hash_list.cpp)
target_compile_definitions(idf_storage PUBLIC LINUX_TARGET=1)
target_compile_options(idf_storage PRIVATE -std=gnu++20 -w)
target_include_directories(idf_storage SYSTEM PUBLIC ${nvs}/src ${nvs}/include ${nvs}/private_include ${idf}/heap/include)
target_link_libraries(idf_storage PUBLIC idf_update)

include(${PROJECT_SOURCE_DIR}/tests/support/commit.cmake)
add_executable(storage_cuts storage_cuts_main.cpp ${PROJECT_SOURCE_DIR}/tests/support/rom_crc.cpp)    # a command: every power cut of a list of writes, for tools/hw/moving_cases.py
target_link_libraries(storage_cuts PRIVATE idf_storage commit_of_program ot3_flags)

# Our adapter to these functions, the same file as on the device.

file(GLOB update_test_sources CONFIGURE_DEPENDS cases/*.cpp sim/*.cpp)
add_executable(update_tests ${update_test_sources} ${adapter}/src/idf_slots.cpp ${adapter}/src/web_self_test.cpp ${PROJECT_SOURCE_DIR}/tests/unit/main.cpp)
target_include_directories(update_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${adapter}/include ${adapter}/src
                           ${PROJECT_SOURCE_DIR}/firmware/components/board/include ${PROJECT_SOURCE_DIR}/tests/support)
target_include_directories(update_tests SYSTEM PRIVATE ${PROJECT_SOURCE_DIR}/third_party)
target_link_libraries(update_tests PRIVATE core old_bootloader idf_storage idf_update ot3_flags Threads::Threads)
ot3_test(update_tests)
target_compile_definitions(update_tests PRIVATE OT3_INSTALLER_NOTES="${PROJECT_SOURCE_DIR}/tests/install/our_notes.txt")
