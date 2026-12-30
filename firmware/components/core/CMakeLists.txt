# The control logic from core/ of the repository, the same files as in the PC tests.
set(root "${CMAKE_CURRENT_LIST_DIR}/../../../core")
file(GLOB sources "${root}/src/*.cpp" "${root}/src/update/*.cpp")
idf_component_register(SRCS ${sources} INCLUDE_DIRS "${root}/include")
target_compile_options(${COMPONENT_LIB} PRIVATE -std=gnu++20 -ffp-contract=off -Wall -Wextra -Werror=missing-field-initializers)
