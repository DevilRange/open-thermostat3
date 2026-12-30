# LVGL from third_party/ with the settings that the PC build uses too.
set(root "${CMAKE_CURRENT_LIST_DIR}/../../..")
file(GLOB_RECURSE sources "${root}/third_party/lvgl/src/*.c")
idf_component_register(SRCS ${sources} REQUIRES heap)
target_include_directories(${COMPONENT_LIB} SYSTEM PUBLIC "${root}/third_party/lvgl" "${root}/third_party/lvgl_config")   # SYSTEM: no warnings about its headers
target_compile_options(${COMPONENT_LIB} PRIVATE -w)
