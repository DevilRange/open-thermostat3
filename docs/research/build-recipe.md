# How the vendor built 3.0.0

For Build and Verification. Goal: make our library code as equal as possible to the original's. Read from `3.0.0-stock.bin`, 2026-12-29. Nothing was compiled for this, so
settings marked [?] still need a test build. Tags: [C] seen in the image (address or data), [W] public source (IDs in `../sources.md`), [E] emulator, [?] deduced.

## 1. Versions

| Part | Version | How known |
|---|---|---|
| ESP-IDF | **v5.5.5** (build tag of the app `t3-2.2.3-400-g461171cd`, project `ot-thermostat-ard-idf`, 2026-08-23) | [C] application description |
| Bootloader | same IDF, built the same day | [C] vendor's web flasher file |
| Compiler | GCC 14.2 or near it, but **not** esp-14.2.0_20260121, the one belonging to v5.5.5 | [C] ours (20260121) has 692 SALT/SALTU instructions in 323 functions, also in the C library that comes with the compiler; the original has none in 9,956 functions. Which version it was is open. No effect on behaviour known |
| C library | **picolibc**, not newlib. Not the default in 5.5, so it was chosen | [C] `picolibc_init.c` path |
| mdns | **1.11.3** | [C] all function names in the image exist in 1.11.3 and not all in 1.11.2; 1.12.0 came out after the build date [W component registry] |
| LVGL | **8.4.0** (or a later state of the 8.x branch) | [C] order of calls in `lv_scr_load_anim` (0x42071a54) as in 8.4.0, not as in 8.3.11 |
| LovyanGFX | 1.2.x, not newer than 1.2.27 | [C] RGB bus code present; the RGB files are the same in 1.2.20 and 1.2.36, so the exact version is open. Limit from release dates [W] |
| ArduinoJson | 7.x, not newer than 7.4.3 | [?] style of the code and release dates |
| AHT20 driver | SparkFun's Arduino library, ported to IDF | [C] sequence and constants |
| STM32 loader | third-party style ROM bootloader client | [?] origin not found |
| Arduino core | **none**, although the project is still called `ard-idf` | [C] no Arduino texts since 2.2.4.alpha2 |
| From IDF itself | NimBLE, lwIP, mbedTLS 3.6, esp-mqtt, wifi_provisioning, protocomm, protobuf-c, esp_http_server, esp_http_client, esp_https_ota, esp_netif, espcoredump | [C] paths and log tags |

Fonts: Montserrat 14, 20, 26, 32, 36, 38 as shipped with LVGL 8 (line heights match), plus one large font with line height 72 that is not among them.

## 2. Settings that can be read from the image

"Default" means the default of v5.5.5 where known.

| Option | Value | Evidence |
|---|---|---|
| `ESPTOOLPY_FLASHMODE` | **QIO** (quad); ours stays with DIO, decision 0009 | [C] app: read mode 5 given to the flash driver at 0x4209d945; boot loader: see "All options", flash. The image header says "dio" for both, it proves nothing |
| `ESPTOOLPY_FLASHFREQ`, `FLASHSIZE` | 80 MHz, 8 MB | [C] image header |
| `PARTITION_TABLE_CUSTOM` | table in spec 05a, 2.4 | [C] |
| `BOOTLOADER_APP_ROLLBACK_ENABLE` | y (default n) | [C] app 0x4209b700, 0x4209b9f8; bootloader 0x403ccbe0 |
| `BOOTLOADER_LOG_LEVEL_NONE` | y | [C] no log texts in the bootloader |
| `SPIRAM`, `SPIRAM_MODE_OCT`, `SPIRAM_SPEED_80M` | y | [C] octal driver and timing texts; 80 MHz [?] also W V07 |
| `SPIRAM_FETCH_INSTRUCTIONS`, `SPIRAM_RODATA` (together `SPIRAM_XIP_FROM_PSRAM`) | **y** | [C] two error texts that are compiled only then |
| `COMPILER_OPTIMIZATION_ASSERTIONS_ENABLE` | y, with texts | [C] file, line, function in assertions |
| `COMPILER_STACK_CHECK_MODE_...` | on; level NORM or STRONG open | [C] check in functions with buffers |
| `COMPILER_CXX_EXCEPTIONS`, `CXX_RTTI` | n | [?] |
| `COMPILER_HIDE_PATHS_MACROS` | y (default) | [C] paths start with `/IDF` and `./main` |
| `APP_REPRODUCIBLE_BUILD` | n | [C] build date and time are in the image |
| `LIBC_PICOLIBC` | y | [C] |
| `NEWLIB_NANO_FORMAT` | n | [C] all system tasks have the 512 extra bytes of stack |
| `LOG_VERSION_1`, colours | y | [C] colour codes in the texts |
| `LOG_DEFAULT_LEVEL`, `LOG_MAXIMUM_LEVEL` | **WARN** for ESP-IDF's own parts; the vendor's files print INFO texts of their own | [C] the error and warning texts of ESP-IDF are in the image, its INFO texts are not |
| `FREERTOS_HZ` | 1000 (default 100) | [C] |
| `PM_ENABLE`, `FREERTOS_USE_TICKLESS_IDLE` | y | [C] light sleep configured at run time |
| `ESP_MAIN_TASK_STACK_SIZE` | 4096 (default 3584) | [C] 4608 - 512 |
| `ESP_TIMER_TASK_STACK_SIZE` | 2048 (default 3584) | [C] 2560 - 512 |
| `ESP_SYSTEM_EVENT_TASK_STACK_SIZE` | 2000 | [C] 2512 - 512 |
| `LWIP_TCPIP_TASK_STACK_SIZE` | 2560 | [C] 3072 - 512 |
| `BT_NIMBLE_HOST_TASK_STACK_SIZE` | 4096 | [C] |
| `ESP_TASK_WDT_TIMEOUT_S`, `_PANIC`, `_CHECK_IDLE_TASK_CPU0/1` | 5, y, n, n; the app then sets 30 s and both idle tasks | [C] 0x3c16dd28, 0x3fc9dca4 |
| `ESP_COREDUMP_ENABLE_TO_FLASH`, ELF format | y | [C] |
| `LWIP_TCP_WND_DEFAULT` | 5760 | [C] 0x420aae48 |
| `LWIP_MAX_SOCKETS` | 16 (default 10) | [C] `httpd_start` (0x420c15d8) takes up to 13 connections, compared at 0x420c1600; ESP-IDF refuses more than `LWIP_MAX_SOCKETS` - 3 |
| `HTTPD_MAX_REQ_HDR_LEN`, `HTTPD_MAX_URI_LEN`, `HTTPD_WS_SUPPORT` | 2048, 512, y | [C] 0x4203bd44 |
| `ESP_WIFI_STATIC_RX_BUFFER_NUM`, `DYNAMIC_RX`, `STATIC_TX`, `CACHE_TX`, `RX_BA_WIN` | 6, 32, 6 (static type), 32, 12 | [E] structure passed to `esp_wifi_init` |
| AMPDU RX and TX, AMSDU TX, CSI, nano format, NVS | on, on, off, off, off, on | [E] same |
| Management RX buffers, short management buffers | 5, 32 | [E] same |
| Wi-Fi task core | 0 | [E] same |
| `MBEDTLS_CERTIFICATE_BUNDLE` | y, probably the "common" list | [C] 41 certificate names; list [?] |
| `MBEDTLS_HARDWARE_AES`, `SHA`, `MPI` | y | [C] |
| mbedTLS ARIA, CCM, PSK suites | y | [C] |
| `MBEDTLS_SSL_PROTO_TLS1_3`, `ESP_TLS_PSK_VERIFICATION` | n | [C] |
| `UART_ISR_IN_IRAM` | n | [C] |
| Bluetooth | NimBLE host only, controller log off | [C] |

LVGL (`lv_conf`): 16-bit colour, own allocator that uses PSRAM (0x42087ae4), tick from `esp_timer`, 130 dpi, dark default theme [C, E].
Widgets in use: button, image button, label, image, arc, slider, switch, checkbox, drop-down, roller, spinbox, text area, keyboard, tab view.

**Known price of running from PSRAM:** v5.5.5 has faults with this option that 5.5.6 fixes. The comparison build needs the option, the build for the house needs the newer IDF (decision 0004).

## 3. Not known, and how to find out

Build one IDF program with these libraries, then compare function sizes with a list of the original's (address, size). Order by how much they change:

1. **Optimisation:** size (`-Os`), speed (`-O2`) or debug (`-Og`). Build LVGL and mdns three times; the sizes tell at once. Good probes: `lv_scr_load_anim` 109 bytes, mdns functions between 0x4206a800 and 0x42071930.
2. Stack protector level: functions with and without the check in lwIP and esp-mqtt.
3. LovyanGFX and ArduinoJson version: by size once 1 is known.
4. Which code lies in internal RAM: **answered 2026-12-30**, see "Code in internal RAM" below.
5. What lies in PSRAM: **answered 2026-12-30**, see "What lies in internal memory and what in PSRAM" below.
6. NimBLE: number of connections, buffer counts: **answered**, same place.
7. Vendor-supplied libraries (Wi-Fi, PHY, Bluetooth controller) are binary and part of the IDF tag, so they should match byte for byte. **Check these first:** if they differ, the IDF state is not v5.5.5 as released.
   The PHY texts say "Apr 13 2026".

Byte equality of the whole image is not reachable: the vendor's code is new, so all addresses move. Compare function by function with addresses masked.

### All options of ESP-IDF, group by group

Method [C]: all functions of our comparison build (d537b1b, ESP-IDF 5.5.5) and of the original were brought into a form without addresses and compared: 6,764 of 9,927 are the same. "Same function" below means: same machine code,
so the same options are built in; values that lie in data were read separately. First address = original. "Differs" = found and not the same in ours.
All groups have been gone through; lwIP a second time with ours built without IPv6 (90aad4b, ESP-IDF 5.5.7). Only the rows of the table differ; what is left are functions that the
compiler has put together in another way (looked at by their constants and texts, not instruction by instruction).

| Group | Option | Original | Mark | Where |
|---|---|---|---|---|
| Brownout | `ESP_BROWNOUT_DET`, `_LVL` | on, level 7 (the highest voltage) | read, same | 0x420071c0, settings 0x3c16d9ef |
| | `ESP_BROWNOUT_USE_INTR` | y: message, then restart | read, same | handler 0x40376b60 |
| Watchdogs | `ESP_INT_WDT`, `_TIMEOUT_MS`, `_CHECK_CPU1` | y, 800, y | read, same | 0x42005514, 0x420055c8 |
| | `ESP_TASK_WDT_INIT`, `_TIMEOUT_S`, `_PANIC`, idle tasks | y, 5, y, none watched; later the app: 30 s, both idle tasks | read, same | 0x42134db4, 0x3c16dd28; 0x4209dd20, 0x4209e250 |
| | `BOOTLOADER_WDT_ENABLE`, `_DISABLE_IN_USER_CODE` | y, n: the app switches it off at start | read, same | 0x4200509c, 0x42004c60 |
| | `BOOTLOADER_WDT_TIME_MS` | - | not read yet (lies in the boot loader, which stays the vendor's) | |
| Panic | `ESP_SYSTEM_PANIC_...`, `_REBOOT_DELAY_SECONDS` | print and restart, 0 | read, same | 0x42134b5c, 0x420056fc, 0x420058b4 |
| | `ESP_PANIC_HANDLER_IRAM` | n | read, same | in flash |
| | `ESP_SYSTEM_MEMPROT_FEATURE`, `_LOCK` | y, y | read, same | error text of the lock; 0x4200804c |
| | `FREERTOS_CHECK_STACKOVERFLOW_CANARY` | y | read, same | 0x403849c8 |
| | `FREERTOS_WATCHPOINT_END_OF_STACK` | **y** | differed, taken over | text "Stack canary watchpoint triggered (" in 0x420059d4 |
| | `HEAP_POISONING_LIGHT` | **y** | taken over | guard values at 0x403753F0 |
| Core dump | to flash, ELF, CRC32, `_CHECK_BOOT`, `_LOGS` | y | read, same | 0x4200d05c, 0x4200cd80, 0x4200cf00 |
| | `ESP_COREDUMP_STACK_SIZE` | 1792 | read, same | 0x4200ca14 |
| | `ESP_COREDUMP_CAPTURE_DRAM` | n | read, same | 0x4200de98 |
| Restart | `BOOTLOADER_RESERVE_RTC_MEM` (comes with `BOOTLOADER_SKIP_VALIDATE_IN_DEEP_SLEEP`) | **y, 16 bytes** | differed: **fault of ours**, see below; taken over | 40 reserved bytes from 0x600FFFD8; 0x42006770; boot loader 0x403cb798 |
| Clock | `RTC_CLK_SRC` | internal RC | read, same | 0x4200509c |
| | `RTC_CLK_CAL_CYCLES` | **576** | differed (1024), taken over | 0x42004fd0 |
| Identity | `ESP32S3_UNIVERSAL_MAC_ADDRESSES` | **two** | differed (four), taken over | 0x4209f724 |
| FreeRTOS (found on the way) | `IDLE_TASK_STACKSIZE` | 1,160 in all, that is 1,100 and 60 for the watchpoint | differs on purpose, ours 1,536 | 0x40384d28 |
| | `IDLE_TIME_BEFORE_SLEEP` | **6** | differed (8), taken over | 0x403867c4 |
| PSRAM (found on the way) | `SPIRAM_ALLOW_BSS_SEG_EXTERNAL_MEMORY` | y, 14,920 bytes from 0x3C230000 | read, same | fixed data of NimBLE, lwIP, Wi-Fi |
| lwIP | `LWIP_IPV6` | **n** | differed, taken over | none of the IPv6 files in the texts; TCP header 54 bytes (0x420ad498), network structure 84 bytes (0x420b4394) |
| | `LWIP_TCP_MSS`, `LWIP_DHCP_OPTIONS_LEN` | **1436**, **128** | differed (1440, 69), taken over | 0x420adf28, 0x420aeee0 |
| | `LWIP_TCP_HIGH_SPEED_RETRANSMISSION` | **n**: `TCP_RTO_TIME` 3000, `TCP_SYNMAXRTX` 6 | differed (1500, 12), taken over | 0x420ab268, 0x420ab6dc |
| | `LWIP_TCP_SND_BUF_DEFAULT`, `TCP_MAXRTX`, `DHCP_DOES_ARP_CHECK`, `TCP_SACK_OUT` | 5760, 12, y, n | read, same | 0x420ab268, 0x420ab6dc, 0x420b2200, 0x420abd1c |
| | `LWIP_TCP_MSL`, `LWIP_TCP_FIN_WAIT_TIMEOUT` | **15000**, **5000** | differed (60000, 20000), taken over: ours kept a closed connection for 120 s, the original for 30 s | 0x420ab6dc |
| | `LWIP_DHCP_RESTORE_LAST_IP` | **y** | differed, taken over: the last address is kept in `nvs`, name space `dhcp_state`, key = number of the network interface (1 for the station), 4 bytes, and asked for first after a restart | 0x420afcaf, 0x420b233c, 0x420b2380 |
| mdns | all | version 1.11.3 | same but for IPv6 | 0x4206c234 and others |
| Web server | `HTTPD_WS_PRE_HANDSHAKE_CB_SUPPORT`, `_POST_...` | y, **n** | the second differs on purpose: ours uses the callback | an entry of the address list has 28 bytes (0x420c31b4), in ours 32 |
| TLS | role; `MBEDTLS_SSL_RENEGOTIATION` | **client only**; **n** | differed, taken over | no server functions; context 36 bytes smaller (0x420bca44) |
| | key exchanges; curves | **ECDHE-RSA, ECDHE-ECDSA, PSK**; **secp256r1, secp384r1, x25519** | differed (8 kinds, 12 curves), taken over | 38 names of cipher suites, 3 of curves; 0x420cd940 |
| | `MBEDTLS_SSL_KEEP_PEER_CERTIFICATE` | **n** | differed, taken over: ours kept the server's certificate as long as the connection lived | session 136 bytes (0x420c60ec), ours 128; 0x420c630c, 0x420c71c4 |
| | `ESP_TLS_CLIENT_SESSION_TICKETS` | y | named difference, ours n: only functions that a program has to call itself | text in 0x420bccd0 |
| Wi-Fi security | `ESP_WIFI_ENABLE_WPA3_SAE`, `_SAE_H2E`, `_SAE_PK`, `_WPA3_OWE_STA` | y | read, same | 123 functions the same |
| Bluetooth | `BT_CTRL_MAIN_XTAL_PU_DURING_LIGHT_SLEEP` | **y** | differed, taken over: without it a unit with Bluetooth on never goes to light sleep | 0x42056cdc |
| | `BT_NIMBLE_ROLE_PERIPHERAL`, `_ROLE_BROADCASTER`, `_GATT_SERVER`, `_SECURITY_ENABLE` | **n** | differed, taken over after a check of the sensors | none of their functions' names in the texts |
| | `BT_NIMBLE_ATT_PREFERRED_MTU` | **64** | differed (256), taken over | 0x42058f78 |
| Wi-Fi driver | `ESP_WIFI_ENTERPRISE_SUPPORT`; `ESP_WIFI_FTM_ENABLE` with initiator and responder | **n**; **y** | differed (y; n), taken over, FTM if it is cheap in internal memory | features 0x2f in the start settings, 0x42033a95 |
| | `_STA_DISCONNECTED_PM_ENABLE`, `_SLP_DEFAULT_...`, `_MGMT_SBUF_NUM`, `_ESPNOW_MAX_ENCRYPT_NUM`, access point's message 752 | y; 50, 10, 15; 32; 7 | read, same | 0x42033a7f to 0x42033ad4, 0x420b786c |
| Light sleep | `PM_SLP_DISABLE_GPIO` or `ESP_SLEEP_GPIO_RESET_WORKAROUND` (same effect) | y | read, same | 0x4200713f, 0x42007145 |
| | `ESP_SLEEP_FLASH_LEAKAGE_WORKAROUND`, `_PSRAM_...`; `PM_POWER_DOWN_CPU_IN_LIGHT_SLEEP`, `_TAGMEM_...` | y | read, same | 0x4200700c; 0x420096ec, 0x4209ef94 |
| | `ESP_SLEEP_WAIT_FLASH_READY_EXTRA_DELAY`, `PM_LIGHTSLEEP_RTC_OSC_CAL_INTERVAL`, `ESP_PHY_MAC_BB_PD` | 2000, 1, n | read, same | 0x42008a58, 0x42008f08, 0x42008f6c |
| Flash | `ESPTOOLPY_FLASHMODE` | **QIO**, boot loader and app | differs on purpose, decision 0009 | 0x4209d945; boot loader 0x403c8848 |
| | makers of flash chips; pause while erasing | the same drivers; every 20 ms | read, same | texts; 0x4038d354 |
| | `SPI_FLASH_BROWNOUT_RESET`, `_XMC` | y | read, same | 0x4038b76c, 0x4038b784, 0x4038b790 |
| Heap, FreeRTOS, NVS, core dump | everything else | - | same functions (418 of 472 looked at), the rest differs by the compiler only | |
| Log | `LOG_DEFAULT_LEVEL` of ESP-IDF | **WARN** | same since the version after 1.0.0 (design decision 80); 0.9.0 and 1.0.0 had INFO | texts of ESP-IDF's messages of level I are missing |
| Compiler | stack check, assertions with text | y, y | read, same | "Stack smashing", "assert failed" |

Many of these values (576, two addresses, watchpoint, light guarding, 4,096 and 0 for PSRAM, rollback, deep-sleep check) are also in Espressif's public settings for the Arduino libraries [W `esp32-arduino-lib-builder`, `defconfig.common`
and `.esp32s3`]. That list is a good hint for the open groups, not a proof: memory protection, stack sizes, C library and log colours differ from it.

**Reserved RTC memory (fault of ours) [C, E], repaired with the option:** the vendor's boot loader writes 16 bytes to 0x600FFFF0 at every start. In the original these bytes are kept free. In ours ESP-IDF's record for the clock lies there (0x600FFFE8 to
0x600FFFFF, with its checksum), so it is destroyed at every restart. ESP-IDF then counts all ticks since power-on again, with the calibration of this moment only. The clock jumps by (time since power-on) x (change of the internal
oscillator's calibration): 0.5 % after 10 days are 1.2 hours (example, the real drift is not known). The next answer of a time server corrects it; without network it stays, and the schedule follows the wrong time. With our own boot loader
it does not happen, therefore no test showed it. With the option the record lies where the original has it, so the clock also survives the change from one to the other.
Run with the vendor's boot loader, the calibration of the first start made 10 % too high on purpose, restart after 8 to 10 s [E]:

| | without the option (d537b1b) | with it (90aad4b) |
|---|---|---|
| record after `esp_restart()` | destroyed | kept |
| clock across `esp_restart()` | +2.19 s, about 1.24 s of it wrong | +1.01 s, the time that the restart takes |
| clock after a crash | about 1.5 s wrong | about 1.2 s wrong |
| integral of the PID at 0x50000000 | unharmed | unharmed |

What is left after a crash comes from ESP-IDF, so the original has it too: without an orderly end the running time since the start is calculated again from the ticks. The error is running time x error of the calibration.

**Flash mode: who sets it [C].** Two places, both in quad in the original. (1) The **boot loader** switches the flash chip to quad (a bit that the chip keeps) and sets the read mode of the cache; the app never changes that. (2) The **app** sets the
mode of the flash driver, which reads settings, the update and the core dump. So ours, started by the vendor's boot loader, reads its program in quad like the original, and only the driver uses dual. The driver leaves the
chip's quad bit as it is (`spi_flash_common_set_io_mode`), dual reading works with it set or not, and going back to the original finds everything as before. The boot loader looked at is the one of the vendor's web flasher; whether the
test unit has the same one is [?], but both cases work.

**The vendor's boot loader against ours [C]:** all registers, functions of the chip's own program and texts that the two files use were listed and compared. The vendor's has only two things more: quad mode and the 16 bytes at 0x600FFFF0.
So there is nothing else that our program has to know of it: the watchdog that it leaves running (the app switches it off), console, clocks and memory are as with ours. It starts our image in the emulator [E].

### Code in internal RAM (point 4)

Method [C]: the functions of the libraries of v5.5.5 (radio: the vendor files `.a`; the rest: our own comparison build) were cut into pieces without addresses and searched in the image, in the RAM part
(0x40374000 to 0x4038d72c) and in the flash part (0x42000020 to 0x42135fa4). A function counts as found when at least half of its searchable bytes lie together in one place.
Only functions that our own build links are counted; "open" = not found or too short to tell.

| Section in the library | Belongs to option | In RAM | In flash | Open | Option in 3.0.0 |
|---|---|---|---|---|---|
| `.wifi0iram` (libpp, libnet80211) | `ESP_WIFI_IRAM_OPT` | 0 | 24 (7,139 bytes) | 1 | **n** (default y) |
| `.coexiram` (libcoexist) | `ESP_WIFI_IRAM_OPT` | 0 | 1 (73) | 1 | same |
| `.wifirxiram` | `ESP_WIFI_RX_IRAM_OPT` | 2 (46), chance | 8 (3,221) | 3 | **n** (default y) |
| `.wifislprxiram` | RX or SLP | 0 | 26 (6,019) | 10 | both n |
| `.wifislpiram` (all in the library) | `ESP_WIFI_SLP_IRAM_OPT` | 0 | 33 (2,316) | 22 | n (default) |
| `.wifiextrairam` (all in the library) | `ESP_WIFI_EXTRA_IRAM_OPT` | 0 | 24 (4,451) | 15 | n (default) |
| `.iram1` of `libbtdm_app.a` | in RAM unless `BT_CTRL_RUN_IN_FLASH_ONLY` | 80 (18,963) | 0 | 20 | n (default) |
| `.iram1` of `libphy.a` | always in RAM | 32 (3,754) | 0 | 12 | no choice on the ESP32-S3; `ESP_PHY_IRAM_OPT` moves nothing there |

The two "chance" hits are different functions of 23 bytes that fit the same address, 0x40380811. `wifi_sta_receive`, which goes with `ESP_WIFI_IRAM_OPT`, is in flash too (0x420b7e10).

| Other options | 3.0.0 | Evidence |
|---|---|---|
| `SPI_MASTER_ISR_IN_IRAM`, `SPI_SLAVE_ISR_IN_IRAM` | **n** (default y) | [C] each of them forces `GDMA_CTRL_FUNC_IN_IRAM`, and those functions are in flash: 0x4213344a, 0x4213530c, 0x4213537c |
| `LWIP_IRAM_OPTIMIZATION`, `LWIP_EXTRA_...` | n (default) | [C] 31 lwIP functions in flash, none in RAM |
| `PM_SLP_IRAM_OPT` | n (default) | [C] nothing in RAM that our build has in flash |
| `HEAP_PLACE_FUNCTION_INTO_FLASH`, `RINGBUF_PLACE_...`, `FREERTOS_PLACE_FUNCTIONS_INTO_FLASH` | n (default) | [C] `tlsf_malloc` 0x4038981c, `prvSendItemDoneNoSplit` 0x40382ad8, `xTaskIncrementTick` 0x40385790 |
| `SPI_FLASH_PLACE_FUNCTIONS_IN_IRAM`, `LOG_IN_IRAM`, `ESP_TIMER_IN_IRAM`, `ESP_SYSTEM_IN_IRAM`, `RTC_CLK_...`, `RTC_TIME_FUNC_IN_IRAM`, `LIBC_MISC_IN_IRAM` | y (default) | [C] functions found in RAM |
| `SPIRAM_TRY_ALLOCATE_WIFI_LWIP` | y | [C] Wi-Fi 0x4037e244, lwIP 0x420a9740: external memory first, then internal |

Not decided: `ESP_EVENT_POST_FROM_IRAM_ISR` and `GDMA_ISR_HANDLER_IN_IRAM` (their functions were found in neither part; those of the second are only linked when somebody registers a DMA callback, and our build
does not have them either). Leave both at the default, y. `ESP_PERIPH_CTRL_FUNC_IN_IRAM` is y without the SPI options too, and `periph_module_reset` is in RAM (0x40380dba; 28 of 44 bytes, none in flash).

Checks of the method: `UART_ISR_IN_IRAM` was known to be n from other evidence, and its interrupt function comes out in flash (1,216 of 1,331 bytes, 0x420a0a5c). In a sample of ordinary radio functions, which must be in flash,
126 were found there and 3 in RAM, all three 24 bytes or shorter; 102 were not found and 71 are too short to tell.

**Sum:** our image with Wi-Fi and MQTT has 100,864 bytes of code in RAM; the Bluetooth build adds 21,642, together 122,506 (calculated from the linker maps, not built).
Without the two Wi-Fi options 18,234 less, without the two SPI options 489 less: **103,783**. The original has 104,236, so 453 bytes (0.4 %) are not explained.

### What lies in internal memory and what in PSRAM (points 5 and 6)

Read from the machine code [C]; nothing here was measured at run time. "Ours" = the generated options of the Bluetooth and network branches on 2026-12-30.

| Subject | 3.0.0 | Address | Ours |
|---|---|---|---|
| `SPIRAM_MALLOC_ALWAYSINTERNAL` | 4096: up to 4,096 bytes `malloc` tries internal memory first, above that PSRAM first; each falls back to the other | 0x4200ac2a | same |
| `SPIRAM_MALLOC_RESERVE_INTERNAL` | **0**: the main task makes no reserve | 0x42134db4 | 32768 (default) |
| `SPIRAM_TRY_ALLOCATE_WIFI_LWIP` | y: PSRAM first, then internal | 0x4037e244, 0x420a9740 | same |
| mbedTLS memory | **`MBEDTLS_DEFAULT_MEM_ALLOC`**: plain `calloc`, so the 4,096 rule decides | 0x420d1814 | `INTERNAL_MEM_ALLOC` (default) |
| `MBEDTLS_SSL_IN_CONTENT_LEN` | **6144**; buffer 6,477 bytes, so in PSRAM | 0x420c65a0 | 16384 (default) |
| `MBEDTLS_SSL_OUT_CONTENT_LEN` | **2048**; buffer 2,381 bytes, so internal | 0x420c65f5 | 4096 (default) |
| `MBEDTLS_DYNAMIC_BUFFER` | n: both buffers are taken when the connection is set up | 0x420c6574 | same |
| NimBLE memory | internal only | 0x40377664 | same |
| mdns memory | internal only | 0x4206eec0 | same |
| Task stacks | internal, all of them; the web server's too (its `task_caps` are the default, 6,144 bytes) | 0x403870cd, 0x4203bd44 | not compared |
| LVGL objects | PSRAM | 0x42087ae4 | see `docs/resource-budget.md` |
| STM32 update, 4,096-byte block | PSRAM | 0x4202d224 | not compared |
| Wi-Fi buffers | numbers in section 2; they come through the Wi-Fi rule above, except those that the driver asks for as internal | 0x4037e244, 0x4037e2b0 | numbers same |

NimBLE's pools, all internal, with the block size as it is stored:

| Option (`BT_NIMBLE_...`) | 3.0.0 | Bytes | Ours (default) | Bytes |
|---|---|---|---|---|
| `MSYS_1_BLOCK_COUNT` x `SIZE` | **4 x 128** | 512 | 12 x 256 | 3,072 |
| `MSYS_2_BLOCK_COUNT` x `SIZE` | **4 x 256** | 1,024 | 24 x 320 | 7,680 |
| `TRANSPORT_ACL_FROM_LL_COUNT` | **5** (x 300, as with `ACL_SIZE` 255) | 1,500 | 24 (x 300) | 7,200 |
| `TRANSPORT_EVT_COUNT` | **4** (x 72) | 288 | 30 | 2,160 |
| `TRANSPORT_EVT_DISCARD_COUNT` | **2** (x 72) | 144 | 8 | 576 |
| commands: 2 with `HS_FLOW_CTRL`, else 1 | **2** (x 260), so `HS_FLOW_CTRL` **y** | 520 | 1 | 260 |
| **Together** | | **3,988** | | **20,948** |

Addresses: 0x420558a8 and 0x42055914 (MSYS), 0x42057358 and 0x420573c4 (transport). More of NimBLE: `MAX_CONNECTIONS` **1** (0x4205783d; ours 3), `GATT_MAX_PROCS` **1** (0x42051569; ours 4),
`STATIC_TO_DYNAMIC` **n** (0x42057358 has no step for it; ours y; it moves memory between fixed and dynamic, it does not save it).
With so few receive blocks the flow control is needed: it tells the controller how many are free. Take the counts and `HS_FLOW_CTRL` over together.

Bluetooth controller (structure at 0x3c1ddc80): the same as ours (6 activities, code in RAM) except **`BT_CTRL_MODEM_SLEEP` y, mode 1, clock from the main crystal**; ours n. This is not about memory: with it the
controller sleeps between radio events.

**What it means for our internal memory** (calculated, not measured): NimBLE's pools 16,960 bytes less. A TLS connection takes 2,381 bytes of internal memory for its buffers instead of 21,146.
The price of 6,144 bytes for receiving: a server that sends larger TLS records cannot be read; the original has this limit as well.

## 4. What fills the image

Total 2,353,248 bytes: code in flash 1,269,604; constants 954,728; code in IRAM 104,236; initial data 24,400.

### Code in flash
Ranges from log tags, source paths and the linker's file order. Boundaries inside IDF are good to a few KB; the last three rows mix several owners.

| Part | Bytes | Share |
|---|---|---|
| **Vendor: logic, web, MQTT, sensors, storage** | 191,056 | 15 % |
| **Vendor: screen pages** | 27,068 | 2 % |
| **Literals, nearly all used by vendor code** | 18,444 | 1.5 % |
| Wi-Fi (supplicant, 802.11, MAC) | 184,320 | 15 % |
| LVGL | 159,180 | 13 % |
| mbedTLS | 78,848 | 6 % |
| Bluetooth controller | 59,864 | 5 % |
| lwIP | 55,376 | 4 % |
| IDF drivers, power, partitions, update, flash, timers | 55,288 | 4 % |
| NimBLE host | 50,728 | 4 % |
| IDF system, core dump, C++ start | 40,680 | 3 % |
| esp_netif, Wi-Fi start, LEDC, others | 37,228 | 3 % |
| TLS, HTTP client and server, https_ota | 33,616 | 3 % |
| PHY | 31,228 | 2 % |
| mdns | 28,976 | 2 % |
| Provisioning, protocomm, protobuf-c | 23,620 | 2 % |
| picolibc | 20,224 | 2 % |
| LovyanGFX and AHT20 driver | 13,236 | 1 % |
| esp-mqtt | 11,496 | 1 % |
| libstdc++ | 4,100 | 0.3 % |
| Coexistence, netif, others | 52,224 | 4 % |
| Small shared functions, some of them the vendor's getters and setters | 39,680 | 3 % |
| I2C, GDMA, event loop, start-up, Wi-Fi remainder | 53,124 | 4 % |

### Constants

| Part | Bytes |
|---|---|
| Fonts (7) | about 385,000, of which the 72-line font 148,000 |
| Pictures, 23 of them, RGB565 with alpha | 193,920 |
| Texts and tables of vendor and libraries in the first part | about 170,000 of text |
| Web pages, 22 gzip files (212 KB unpacked) | 70,676 |
| Certificates | about 18,000 |
| Rest: library tables | remainder |

**The vendor's own share** is about 237,000 to 260,000 bytes of code (19 to 20 %) plus about 265,000 bytes of pictures and web pages: roughly **a fifth of the image**. Four fifths of the code are public libraries or
binary libraries that come with IDF. This supports the plan: rewrite a fifth, configure the rest.

Room for us: a slot holds 3,997,696 bytes, so 1.6 MB are free. One smaller large-digit font saves over 100 KB.

## 5. Suggested start for our `sdkconfig.defaults`
Take section 2 as it is, with these deliberate differences for the house build (`firmware/sdkconfig.house`): ESP-IDF 5.5.7 (never 5.5.6, decision 0004); `SPIRAM_XIP_FROM_PSRAM` only after a test of the picture and of flash writes; idle tasks watched from the start; bootloader log level at least "error", to help
in a failure. Each difference belongs in a decision record.
