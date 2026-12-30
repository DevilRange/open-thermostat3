# Wi-Fi with its set-up portal, web server, MQTT. The application calls network.h; the network reaches the application only through unit.h.
#   requests   what requests mean and what they answer; the PC tests all of it (tests/network)
#   wifi       when to connect, search and open the set-up portal, and what the portal answers; as requests
#   mqtt       what the unit tells the broker and takes from it; as requests
#   weather    when to ask a weather service for the outside temperature; as requests
#   weather/device  the request itself, with ESP-IDF's HTTP client
#   server     ESP-IDF's web server around it, and the files of the page
#   services   names in the network (mDNS) and the DNS server of the portal
#   radio      ESP-IDF's Wi-Fi
#   mqtt/device  ESP-IDF's MQTT client
#   src        the parts of the network together; the PC simulation of the device has them too
#   emulator   Ethernet in place of the Wi-Fi and a watch on time and memory, for the emulator only
set(folders requests wifi mqtt mqtt/device weather weather/device server services src)
if(CONFIG_ETH_USE_OPENETH)
    list(APPEND folders emulator)
else()
    list(APPEND folders radio)
endif()
foreach(folder ${folders})
    file(GLOB folder_sources "${CMAKE_CURRENT_LIST_DIR}/${folder}/*.cpp")
    if(folder_sources)
        list(APPEND sources ${folder_sources})
        list(APPEND include_folders ${folder})
    endif()
endforeach()
idf_component_register(SRCS ${sources} INCLUDE_DIRS "include" PRIV_INCLUDE_DIRS ${include_folders} REQUIRES core
    PRIV_REQUIRES board esp_app_format esp_eth esp_event esp_http_client esp_http_server esp_hw_support esp_netif esp_pm esp_timer esp_wifi lwip mbedtls mdns
                  mqtt nvs_flash tcp_transport)
target_compile_options(${COMPONENT_LIB} PRIVATE -std=gnu++20 -ffp-contract=off -Wall -Wextra -Werror=missing-field-initializers -Wshadow -Wconversion)

# The page: every file zipped, below the version of this firmware.
idf_build_get_property(version PROJECT_VER)
idf_build_get_property(python PYTHON)
set(page "${CMAKE_CURRENT_LIST_DIR}/../../web")
set(packed "${CMAKE_CURRENT_BINARY_DIR}/packed")
file(GLOB_RECURSE page_files CONFIGURE_DEPENDS "${page}/*")
add_custom_command(OUTPUT "${packed}/page_data.bin" "${packed}/page_table.inc"
    COMMAND ${python} -I "${CMAKE_CURRENT_LIST_DIR}/pack_pages.py" "${page}" "${version}" "${packed}"
    DEPENDS ${page_files} "${CMAKE_CURRENT_LIST_DIR}/pack_pages.py" VERBATIM)
add_custom_target(packed_pages DEPENDS "${packed}/page_data.bin" "${packed}/page_table.inc")
target_include_directories(${COMPONENT_LIB} PRIVATE "${packed}")
target_add_binary_data(${COMPONENT_LIB} "${packed}/page_data.bin" BINARY DEPENDS packed_pages)
add_dependencies(${COMPONENT_LIB} packed_pages)
