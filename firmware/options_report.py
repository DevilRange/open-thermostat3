#!/usr/bin/env python3
"""Checks the options of a build against those that were read from the original. Usage: options_report.py BUILD_FOLDER/sdkconfig [sdkconfig.house]

The table is that of docs/research/build-recipe.md, sections 2 and 3, under the names of ESP-IDF 5.5. ESP-IDF drops an option silently if another one forbids
it or its name has changed, so the generated file is read and not sdkconfig.defaults. Exit code 1 if an option is different.
An option that shall differ from the original gets our value here, with the original's value and the reason behind it.
Options that only the build for the house has are read from the second file; they have to be in the result too."""
import pathlib
import re
import sys

ORIGINAL = {
    'ESPTOOLPY_FLASHMODE_DIO': 'y', 'ESPTOOLPY_FLASHFREQ_80M': 'y', 'ESPTOOLPY_FLASHSIZE_8MB': 'y',
    'PARTITION_TABLE_CUSTOM': 'y', 'BOOTLOADER_APP_ROLLBACK_ENABLE': 'y', 'BOOTLOADER_LOG_LEVEL_NONE': 'y',
    'BOOTLOADER_SKIP_VALIDATE_IN_DEEP_SLEEP': 'y', 'BOOTLOADER_RESERVE_RTC_MEM': 'y', 'BOOTLOADER_RESERVE_RTC_SIZE': '0x10',
    'SPIRAM': 'y', 'SPIRAM_MODE_OCT': 'y', 'SPIRAM_SPEED_80M': 'y', 'SPIRAM_FETCH_INSTRUCTIONS': 'y', 'SPIRAM_RODATA': 'y',
    'SPIRAM_MALLOC_ALWAYSINTERNAL': '4096', 'SPIRAM_MALLOC_RESERVE_INTERNAL': '0', 'SPIRAM_ALLOW_BSS_SEG_EXTERNAL_MEMORY': 'y',
    'HEAP_POISONING_LIGHT': 'y', 'COMPILER_OPTIMIZATION_SIZE': 'y', 'COMPILER_OPTIMIZATION_ASSERTIONS_ENABLE': 'y', 'COMPILER_STACK_CHECK': 'y',
    'COMPILER_CXX_EXCEPTIONS': 'n', 'COMPILER_CXX_RTTI': 'n', 'COMPILER_HIDE_PATHS_MACROS': 'y', 'APP_REPRODUCIBLE_BUILD': 'n',
    'LIBC_PICOLIBC': 'y', 'LOG_VERSION_1': 'y', 'LOG_COLORS': 'y', 'LOG_DEFAULT_LEVEL': '2', 'LOG_MAXIMUM_LEVEL': '3',
    'FREERTOS_HZ': '1000', 'PM_ENABLE': 'y', 'FREERTOS_USE_TICKLESS_IDLE': 'y', 'FREERTOS_IDLE_TIME_BEFORE_SLEEP': '6', 'RTC_CLK_CAL_CYCLES': '576',
    'FREERTOS_WATCHPOINT_END_OF_STACK': 'y', 'FREERTOS_CHECK_STACKOVERFLOW_CANARY': 'y', 'ESP32S3_UNIVERSAL_MAC_ADDRESSES': '2',
    'ESP_MAIN_TASK_STACK_SIZE': '6144',   # original: 4096. Too little for our pages (docs/resource-budget.md)
    'ESP_TIMER_TASK_STACK_SIZE': '2048', 'ESP_SYSTEM_EVENT_TASK_STACK_SIZE': '2000',
    'LWIP_TCPIP_TASK_STACK_SIZE': '2560', 'BT_NIMBLE_HOST_TASK_STACK_SIZE': '4096',
    'ESP_TASK_WDT_TIMEOUT_S': '5', 'ESP_TASK_WDT_PANIC': 'y', 'ESP_TASK_WDT_CHECK_IDLE_TASK_CPU0': 'n', 'ESP_TASK_WDT_CHECK_IDLE_TASK_CPU1': 'n',
    'ESP_COREDUMP_ENABLE_TO_FLASH': 'y', 'ESP_COREDUMP_DATA_FORMAT_ELF': 'y',
    'LWIP_IPV6': 'n', 'LWIP_DHCP_OPTIONS_LEN': '128', 'LWIP_TCP_MSS': '1436', 'LWIP_TCP_RTO_TIME': '3000', 'LWIP_TCP_SYNMAXRTX': '6', 'LWIP_TCP_MAXRTX': '12',
    'LWIP_TCP_MSL': '15000', 'LWIP_TCP_FIN_WAIT_TIMEOUT': '5000', 'LWIP_DHCP_RESTORE_LAST_IP': 'y',
    'LWIP_TCP_WND_DEFAULT': '5760', 'HTTPD_MAX_REQ_HDR_LEN': '2048', 'HTTPD_MAX_URI_LEN': '512', 'HTTPD_WS_SUPPORT': 'y',
    'ESP_HTTP_CLIENT_ENABLE_HTTPS': 'y',   # original: not known. Not for HTTPS: without it ESP-IDF ignores the next option
    'ESP_HTTP_CLIENT_ENABLE_CUSTOM_TRANSPORT': 'y',   # original: not known. ESP-IDF's time limit begins anew with every byte; our connection ends after 20 s
    'HTTPD_WS_PRE_HANDSHAKE_CB_SUPPORT': 'y',
    'HTTPD_WS_POST_HANDSHAKE_CB_SUPPORT': 'y',   # original: n. Ours sends a new browser its first message from here (web_server.cpp)
    'ESP_WIFI_STATIC_RX_BUFFER_NUM': '6', 'ESP_WIFI_DYNAMIC_RX_BUFFER_NUM': '32', 'ESP_WIFI_STATIC_TX_BUFFER_NUM': '6',
    'ESP_WIFI_CACHE_TX_BUFFER_NUM': '32', 'ESP_WIFI_RX_BA_WIN': '12', 'ESP_WIFI_AMPDU_RX_ENABLED': 'y', 'ESP_WIFI_AMPDU_TX_ENABLED': 'y',
    'ESP_WIFI_AMSDU_TX_ENABLED': 'n', 'ESP_WIFI_CSI_ENABLED': 'n', 'ESP_WIFI_NVS_ENABLED': 'y', 'ESP_WIFI_RX_MGMT_BUF_NUM_DEF': '5',
    'ESP_WIFI_MGMT_SBUF_NUM': '32', 'ESP_WIFI_TASK_PINNED_TO_CORE_0': 'y',
    'ESP_WIFI_ENTERPRISE_SUPPORT': 'n', 'ESP_WIFI_FTM_ENABLE': 'y', 'ESP_WIFI_FTM_INITIATOR_SUPPORT': 'y', 'ESP_WIFI_FTM_RESPONDER_SUPPORT': 'y',
    'ESP_WIFI_IRAM_OPT': 'n', 'ESP_WIFI_RX_IRAM_OPT': 'n', 'SPI_MASTER_ISR_IN_IRAM': 'n', 'SPI_SLAVE_ISR_IN_IRAM': 'n',   # section 3
    'MBEDTLS_CERTIFICATE_BUNDLE': 'y', 'MBEDTLS_HARDWARE_AES': 'y', 'MBEDTLS_HARDWARE_SHA': 'y', 'MBEDTLS_HARDWARE_MPI': 'y',
    'MBEDTLS_CCM_C': 'y', 'MBEDTLS_PSK_MODES': 'y', 'MBEDTLS_KEY_EXCHANGE_PSK': 'y',   # ARIA: no option, always on
    'MBEDTLS_TLS_CLIENT_ONLY': 'y', 'MBEDTLS_SSL_RENEGOTIATION': 'n', 'MBEDTLS_SSL_KEEP_PEER_CERTIFICATE': 'n',
    'MBEDTLS_KEY_EXCHANGE_ECDHE_RSA': 'y', 'MBEDTLS_KEY_EXCHANGE_ECDHE_ECDSA': 'y',
    'MBEDTLS_KEY_EXCHANGE_RSA': 'n', 'MBEDTLS_KEY_EXCHANGE_ECDH_RSA': 'n', 'MBEDTLS_KEY_EXCHANGE_ECDH_ECDSA': 'n',
    'MBEDTLS_KEY_EXCHANGE_ECDHE_PSK': 'n', 'MBEDTLS_KEY_EXCHANGE_RSA_PSK': 'n',
    'MBEDTLS_ECP_DP_SECP256R1_ENABLED': 'y', 'MBEDTLS_ECP_DP_SECP384R1_ENABLED': 'y', 'MBEDTLS_ECP_DP_CURVE25519_ENABLED': 'y',
    'MBEDTLS_ECP_DP_SECP192R1_ENABLED': 'n', 'MBEDTLS_ECP_DP_SECP224R1_ENABLED': 'n', 'MBEDTLS_ECP_DP_SECP521R1_ENABLED': 'n',
    'MBEDTLS_ECP_DP_SECP192K1_ENABLED': 'n', 'MBEDTLS_ECP_DP_SECP224K1_ENABLED': 'n', 'MBEDTLS_ECP_DP_SECP256K1_ENABLED': 'n',
    'MBEDTLS_ECP_DP_BP256R1_ENABLED': 'n', 'MBEDTLS_ECP_DP_BP384R1_ENABLED': 'n', 'MBEDTLS_ECP_DP_BP512R1_ENABLED': 'n',
    'MBEDTLS_DEFAULT_MEM_ALLOC': 'y', 'MBEDTLS_SSL_OUT_CONTENT_LEN': '2048',
    'MBEDTLS_SSL_IN_CONTENT_LEN': '16384',   # original: 6144. A longer piece ends the connection, a kept MQTT message for ever (decision 67, B175)
    'MBEDTLS_SSL_PROTO_TLS1_3': 'n', 'ESP_TLS_PSK_VERIFICATION': 'n', 'UART_ISR_IN_IRAM': 'n',
    'BT_NIMBLE_ROLE_CENTRAL': 'y', 'BT_NIMBLE_ROLE_OBSERVER': 'y', 'BT_NIMBLE_GATT_CLIENT': 'y', 'BT_NIMBLE_ATT_PREFERRED_MTU': '64',
    'BT_NIMBLE_ROLE_PERIPHERAL': 'n', 'BT_NIMBLE_ROLE_BROADCASTER': 'n', 'BT_NIMBLE_GATT_SERVER': 'n', 'BT_NIMBLE_SECURITY_ENABLE': 'n',
    'BT_NIMBLE_MSYS_1_BLOCK_COUNT': '4', 'BT_NIMBLE_MSYS_1_BLOCK_SIZE': '128', 'BT_NIMBLE_MSYS_2_BLOCK_COUNT': '4', 'BT_NIMBLE_MSYS_2_BLOCK_SIZE': '256',
    'BT_NIMBLE_TRANSPORT_ACL_FROM_LL_COUNT': '5', 'BT_NIMBLE_TRANSPORT_EVT_DISCARD_COUNT': '2',
    'BT_NIMBLE_TRANSPORT_EVT_COUNT': '8',   # original: 4. An event without a block restarts the unit; up to 8 can wait during a read (docs/resource-budget.md)
    'BT_NIMBLE_HS_FLOW_CTRL': 'y', 'BT_NIMBLE_MAX_CONNECTIONS': '1', 'BT_NIMBLE_GATT_MAX_PROCS': '1', 'BT_NIMBLE_STATIC_TO_DYNAMIC': 'n',
    'BT_NIMBLE_ENABLED': 'y', 'BT_BLUEDROID_ENABLED': 'n', 'BT_CTRL_LE_LOG_EN': 'n',
    'BT_CTRL_MODEM_SLEEP': 'y', 'BT_CTRL_MODEM_SLEEP_MODE_1': 'y', 'BT_CTRL_LPCLK_SEL_MAIN_XTAL': 'y',
    'BT_CTRL_MAIN_XTAL_PU_DURING_LIGHT_SLEEP': 'y',
}


def options_in(path):
    return dict(re.findall(r'^CONFIG_(\w+)=(.*)$', pathlib.Path(path).read_text(encoding='utf-8'), re.M))


def main():
    present = options_in(sys.argv[1])
    without_radio = present.get('BT_CONTROLLER_DISABLED') == 'y'  # in the emulator: no options of the controller
    expected = ORIGINAL | {name: value for path in sys.argv[2:] for name, value in options_in(path).items()}
    compared = {name: wanted for name, wanted in expected.items() if not (without_radio and name.startswith('BT_CTRL_'))}
    different = [(name, wanted, present.get(name, 'n')) for name, wanted in compared.items() if present.get(name, 'n') != wanted]
    for name, wanted, value in different:
        print(f'option {name}: {value}, wanted {wanted}')
    print(f'options: {len(compared)} compared with those of the original and our own, {len(different)} different')
    return 1 if different else 0


sys.exit(main())
