# The Bluetooth radio through NimBLE (specs/05b, section 7; specs/05e, section 11). The PC builds the same files in tests/device/ with a simulated NimBLE.
# library/ goes between two parts of the real NimBLE, so the PC leaves it out.
file(GLOB sources "${CMAKE_CURRENT_LIST_DIR}/src/*.cpp" "${CMAKE_CURRENT_LIST_DIR}/library/*.cpp")
idf_component_register(SRCS ${sources} INCLUDE_DIRS "include" PRIV_INCLUDE_DIRS "src" REQUIRES board core freertos PRIV_REQUIRES bt log)
idf_component_get_property(library bt COMPONENT_LIB)
set_target_properties(${library} PROPERTIES SYSTEM ON)   # no warnings about its headers
target_compile_options(${COMPONENT_LIB} PRIVATE -std=gnu++20 -ffp-contract=off -Wall -Wextra -Werror=missing-field-initializers -Wshadow -Wconversion)
# library/answer_gate_calls.cpp. --undefined: if NimBLE loses one of these functions, linking fails instead of the protection being gone without a word.
foreach(function ble_hs_hci_cmd_send_buf ble_transport_to_hs_evt_impl)
    target_link_options(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=${function}" "-Wl,--undefined=__wrap_${function}")
endforeach()
