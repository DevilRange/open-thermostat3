# A small program for the emulator: the real parts of the update (F08) and nothing else. run.py builds it once and makes the versions of each test from it.
cmake_minimum_required(VERSION 3.22)
set(parts "${CMAKE_CURRENT_LIST_DIR}/../../../firmware/components")
set(EXTRA_COMPONENT_DIRS "${parts}/core" "${parts}/board" "${parts}/update" "$ENV{OT3_ESP_COMPONENTS}/LovyanGFX")
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
idf_build_set_property(MINIMAL_BUILD ON)
set(PROJECT_VER "0.0.0")
project(open_thermostat3_emulator)
