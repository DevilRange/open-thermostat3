idf_component_register(
    SRCS "app_main.cpp"
    PRIV_REQUIRES
        app app_update bt driver esp_event esp_http_client esp_http_server esp_https_ota esp_lcd esp_netif esp_partition esp_pm esp_psram esp_timer esp_wifi
        espcoredump LovyanGFX mdns mqtt nvs_flash wifi_provisioning)
target_compile_options(${COMPONENT_LIB} PRIVATE -std=gnu++20 -ffp-contract=off -Wall -Wextra -Werror=missing-field-initializers -Wshadow -Wconversion)
