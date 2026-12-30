# Device application of Open Thermostat 3 (ESP32-S3). Build with firmware/build.sh; firmware/README.md says how.
cmake_minimum_required(VERSION 3.22)

if(NOT DEFINED ENV{OT3_ESP_COMPONENTS})
    message(FATAL_ERROR "Source .toolchain/esp/env.sh first, or use firmware/build.sh")
endif()
# Libraries that do not come with ESP-IDF. They lie next to it and are never downloaded by the build.
set(EXTRA_COMPONENT_DIRS "$ENV{OT3_ESP_COMPONENTS}/mdns" "$ENV{OT3_ESP_COMPONENTS}/LovyanGFX")

if(NOT "$ENV{OT3_PATCHED_COMPONENTS}" STREQUAL "")  # these take the place of ESP-IDF's components with the same name; build.sh makes them
    list(APPEND EXTRA_COMPONENT_DIRS "$ENV{OT3_PATCHED_COMPONENTS}")
endif()

# Without this ESP-IDF would take the version from git itself, at the first configuring only: a changed file would not make the number of a release go away.
set(version_file "${CMAKE_BINARY_DIR}.version")
if(NOT EXISTS "${version_file}")
    message(FATAL_ERROR "Use firmware/build.sh: it writes the version (firmware/version.sh) to ${version_file}")
endif()
file(STRINGS "${version_file}" PROJECT_VER)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${version_file}")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
idf_build_set_property(MINIMAL_BUILD ON)  # only what main needs, directly or not
# CONFIG_COMPILER_HIDE_PATHS_MACROS covers ESP-IDF and this folder only. Without this the program tells where the builder's home folder is.
idf_build_set_property(COMPILE_OPTIONS "-fmacro-prefix-map=$ENV{OT3_ESP_COMPONENTS}=/components" APPEND)
# The name is in the image. The builds for the emulator and for the bench have others, so that a thermostat refuses them as an update (F08).
if(OT3_FOR_EMULATOR)
    project(open_thermostat3_emulator)
elseif(OT3_TEST_HANGING_DISPLAY)
    project(open_thermostat3_test)
else()
    project(open_thermostat3)
endif()
