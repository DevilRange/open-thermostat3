# Sources

Every outside fact used in a spec or in code is listed here: what, where (URL, version or commit, date read), licence if code, and what
it was used for. Prefer primary sources: standards, datasheets, vendor documentation, source code. Mark forum posts as such.

| ID | Source | Read | Licence | Used for |
|---|---|---|---|---|
| V01 | Issues 1-102 of https://github.com/diyless/opentherm-thermostat, all comments. Users, plus vendor replies (accounts `diyless` and two developers). Contains issues about all three models | 2026-12-29 | - | reported behaviour and bugs |
| V02 | Issues 1-66 of https://github.com/diyless/opentherm-thermostat3, all comments | 2026-12-29 | - | reported behaviour and bugs |
| V03 | Issues 1-11 of https://github.com/diyless/opentherm-thermostat2, all comments | 2026-12-29 | - | reported behaviour and bugs |
| V04 | Vendor changelog: README of https://github.com/diyless/opentherm-thermostat with its history, 45 commits 2024-02-10 to 2026-09-19 (last 1cf163b) | 2026-12-29 | none stated | version history |
| V05 | Vendor ESPHome component https://github.com/diyless/esphome-opentherm-t3, commit 9045ccb (2026-09-20) | 2026-12-29 | **none: read only, do not copy** | STM32 link |
| V06 | Issues and pull requests 1-14 of V05 | 2026-12-29 | - | STM32 link, display, sensors |
| V07 | Vendor ESPHome configurations https://github.com/diyless/esphome-opentherm-thermostat, commit c79931a (2026-03-07) | 2026-12-29 | MIT | pin map, display, sensors |
| V08 | Issues 1-12 of V07 | 2026-12-29 | - | PID intent, sleep, display |
| V09 | Issues 1-18 of https://github.com/diyless/home-assistant-opentherm-thermostat, and its sample code at da9934f (2022-03-16) | 2026-12-29 | MIT (code) | old behaviour, exhaust temperature |
| V10 | https://github.com/diyless/ot-thermostat-flasher, README (12812e6, 2023-02-22) and issue 1 | 2026-12-29 | none stated | flashing, schedule flag |
| V11 | Issues of https://github.com/diyless/ble-repeater, opentherm-gateway-simple, esp32-wifi-thermostat | 2026-12-29 | - | old behaviour |
| V12 | Vendor blog "Hybrid Heating Mode", 2026-11-22, https://diyless.com/blog/opentherm-thermostat-hybrid-mode | 2026-12-29 | - | Hybrid: stages, settings, defaults |
| V13 | Vendor blog, configuration overview, 2022-10-19, https://diyless.com/blog/opentherm-thermostat-cfg-overview (partly outdated) | 2026-12-29 | - | settings, MQTT topics |
| V14 | Vendor blog, firmware 2.2, 2025-01-25, https://diyless.com/blog/opentherm-thermostat-fw-v2.2 | 2026-12-29 | - | curve, outside sources |
| V15 | Vendor blog, firmware 1.10, 2024-02-25, https://diyless.com/blog/opentherm-thermostat-fw-v1.10 | 2026-12-29 | - | MQTT fields and units |
| V16 | Vendor product page of Thermostat 3 with pictures, https://diyless.com/product/opentherm-thermostat3 | 2026-12-29 | - | hardware, screens |
| V17 | Vendor product pages of Thermostat 1 and 2, https://diyless.com/product/opentherm-thermostat and `opentherm-thermostat2` | 2026-12-29 | - | differences between models |
| V18 | Vendor web flasher https://diyless.com/flasher and its manifests `/firmware/opentherm-thermostat3/<version>/manifest.json` with their HTTP dates | 2026-12-29 | - | versions, flash layout |
| V19 | Vendor comment of 2026-12-03 with sample MQTT messages, https://github.com/BarBaar44/Cloudless-Multiroom-Thermostat/issues/157 | 2026-12-29 | - | state and availability JSON |
| V20 | User attachment `thermostat-config.json` in V02#43: settings backup, firmware 3.0.0, 100 keys. Contains private data of a third party: do not store or publish | 2026-12-29 | - | setting names, defaults |
| V21 | User attachments: 15 s logs in V01#83 and `acv-*.csv` in V01#100 (3.0.1.alpha, 2026-11 and 2026-12), CSV in V01#88 | 2026-12-29 | - | Hybrid states, own analysis |
| V22 | User attachment in V01#2: serial log of a T3 on a 2.2 test build, 2025-01-18/19, 11 h | 2026-12-29 | - | OpenTherm schedule, BLE timeout, own analysis |
| V23 | User attachment `history.csv` in V06#8: HA history, firmware 2.2.2, 2025-10-27 | 2026-12-29 | - | CH min with curve bug, entity list |
| V24 | Forum thread https://community.home-assistant.io/t/85853, posts by the vendor's developer 2020-2023 (sample sketch, T1, T2) | 2026-12-29 | - | background only |
| V25 | Other forum threads on community.home-assistant.io: 337784, 675231, 860934, 945831, 947808, 997183, 1032363 | 2026-12-29 | - | background only, little detail |
| V26 | Vendor blog on ESPHome, 2024-12-05, https://diyless.com/blog/esphome | 2026-12-29 | - | hardware background |
| V27 | Web pages of firmware 3.0.0 with their help texts . Vendor property: read only, not public | 2026-12-29 | **vendor property** | settings, ranges, endpoints |
| V28 | Headers of the images (version, build time, ESP-IDF version) | 2026-12-29 | **vendor property** | build dates |
| V29 | User attachment in V02#24: Home Assistant log with stock MQTT messages, firmware 2.2.x | 2026-12-29 | - | JSON errors |
| P01 | OpenTherm Protocol Specification 2.2, 7 Feb 2003, 35 pages, https://support.wirenboard.com/uploads/short-url/oyYjzxy1Yrz5MB1zi3wHE068KU0.pdf (SHA-256 caf54cbc...83f294327). Original document, copy on a third-party site | 2026-12-29 | © OpenTherm Association, all rights reserved: facts only, do not copy or redistribute | research/opentherm.md |
| P02 | OpenTherm Protocol Specification 4.2, 10 Nov 2020, in https://github.com/rvdbreemen/OTGW-firmware commit 8426da4d40cd, folder "docs/opentherm specification". Members' document republished by a third party | 2026-12-29 | © OpenTherm Association: facts only, do not copy or redistribute | research/opentherm.md |
| P03 | Same repository and commit: "OT spec 2.3b.txt" (data ID list), "New OT data-ids.txt", "OT protocol version information.txt". Transcriptions and **forum notes** (domoticaforum.eu, f=70, t=10893) | 2026-12-29 | repository GPL-3.0; facts only | research/opentherm.md, version differences |
| P04 | OpenTherm Association, https://www.opentherm.eu/ | 2026-12-29 | - | protocol is for members only |
| P05 | OpenTherm library 1.1.5, https://github.com/ihormelnyk/opentherm_library commit 66cded48b0d9 | 2026-12-29 | MIT (file read) | opentherm.md, open-code.md |
| P06 | ESPHome `opentherm` component, https://github.com/esphome/esphome commit b986bb5682d4, esphome/components/opentherm | 2026-12-29 | C++ GPLv3, files name a CC BY-NC-SA 4.0 origin: facts only | cross-check of the ID table and timing |
| P07 | OpenTherm Gateway firmware pages by Schelte Bron, https://otgw.tclcode.com/firmware.html | 2026-12-29 | - | reply times in practice, gateway behaviour |
| P08 | Wikipedia "OpenTherm", https://en.wikipedia.org/wiki/OpenTherm. Secondary, contains an error on start/stop bits | 2026-12-29 | CC BY-SA | comparison only |
| P09 | BTHome format version 2, https://bthome.io/format/ (source: github.com/home-assistant/bthome.io commit d31949a23bf5) | 2026-12-29 | no licence file seen; facts only | research/ble-thermometers.md |
| P10 | BTHome encryption, https://bthome.io/encryption/ (same commit) | 2026-12-29 | as P09 | ble-thermometers.md |
| P11 | BTHome version 1, https://bthome.io/v1/ (same commit) | 2026-12-29 | as P09 | ble-thermometers.md |
| P12 | pvvx thermometer firmware, https://github.com/pvvx/ATC_MiThermometer commit 892142d00f3b: README, src/ (custom_beacon, bthome_beacon, mi_beacon), python-interface test vectors, InfoMijiaBLE documents | 2026-12-29 | MIT-like text without copyright line; SDK separate | ble-thermometers.md: formats, intervals, vectors |
| P13 | ATC1441 thermometer firmware, https://github.com/atc1441/ATC_MiThermometer commit 0ba37a1aefca: README, ATC_Thermometer/ble.c | 2026-12-29 | **none**: facts only | ble-thermometers.md |
| P14 | BLE Monitor, https://github.com/custom-components/ble_monitor commit fea0ba58b23e: ble_parser/atc.py, xiaomi.py, the page of the LYWSD03MMC | 2026-12-29 | MIT (file read) | cross-check of formats; interval of the stock firmware |
| P15 | xiaomi-ble, https://github.com/Bluetooth-Devices/xiaomi-ble commit 22a0eb684cb8: parser.py, tests | 2026-12-29 | Apache-2.0 (file read) | cross-check of MiBeacon |
| P16 | Notes on the stock LYWSD03MMC: https://github.com/Magalex2x14/LYWSD03MMC-info and https://staars.github.io/docs/Bluetooth. **Hobbyist notes** | 2026-12-29 | - | stock broadcast interval |
| P17 | ESP-IDF Programming Guide, tag v5.5.5, https://github.com/espressif/esp-idf/tree/v5.5.5/docs/en (= https://docs.espressif.com/projects/esp-idf/en/v5.5.5/esp32s3/) | 2026-12-29 | Apache-2.0; third-party parts listed in COPYRIGHT.rst | research/esp-idf.md |
| P18 | ESP-IDF source, tag v5.5.5, commit b774170ff46c: Kconfig files, esp_app_format.h, esp_app_desc.h, esp_ota_ops.c, bootloader_utility.c, nvs.h, nvs_storage.cpp, esp_lcd_panel_io_i80.c, NimBLE sample blecent | 2026-12-29 | Apache-2.0 | esp-idf.md: defaults and behaviour |
| P19 | ESP-IDF releases v5.5.5, v5.5.6, v5.5.7 with notes, the commits between them and after v5.5.7 on `release/v5.5`, and the issue tracker, https://github.com/espressif/esp-idf/releases | 2026-12-29, 2026-12-30 | - | esp-idf.md: versions, known problems |
| P20 | ESP-IDF security advisories, https://github.com/espressif/esp-idf/security/advisories | 2026-12-29 | - | esp-idf.md section 12 |
| P21 | ESP-IDF, list of its tools (tag v5.5.5), https://dl.espressif.com/dl/esp-idf/espidf.constraints.v5.5.txt, package index https://pypi.org | 2026-12-29 | - | esp-idf.md: tool versions, sizes, Python 3.14 |
| P22 | Espressif QEMU: https://github.com/espressif/esp-toolchain-docs/tree/main/qemu (README, esp32s3) and https://github.com/espressif/qemu/releases | 2026-12-29 | QEMU GPL-2.0, used as a tool only | esp-idf.md section 10 |
| P23 | https://github.com/Phunkafizer/opentherm_library commit 720cee968e66 | 2026-12-29 | MIT (file read) | open-code.md |
| P24 | https://github.com/jpraus/arduino-opentherm commit e6e8f2e5ca5c | 2026-12-29 | **CC BY-NC-SA 4.0** (file read) | open-code.md, licence warning |
| P25 | https://github.com/sazanof/esp-idf-opentherm commit 7d6bbee9af0c | 2026-12-29 | MIT text naming another person (file read) | open-code.md |
| P26 | https://github.com/CharlesMcBaker/esp-idf-opentherm commit 82fd11f5909a | 2026-12-29 | MIT (file read) | open-code.md |
| P27 | https://github.com/ig0r54/opentherm-rmt commit c6434ea4994c | 2026-12-29 | MIT (file read) | open-code.md |
| P28 | https://github.com/blade-running-man/opentherm-thermostat-firmware commit ccf2b14b30be | 2026-12-29 | Apache-2.0 with NOTICE (files read) | open-code.md |
| P29 | https://github.com/arthurrump/esphome-opentherm commit abd74fcb167f | 2026-12-29 | BSD-2 (file read) | open-code.md |
| P31 | https://github.com/hvxl/otgw commit 1ead7222da85 | 2026-12-29 | own text, non-commercial, no redistribution (file read) | open-code.md, licence warning |
| P32 | https://github.com/rvdbreemen/OTGW-firmware commit 8426da4d40cd | 2026-12-29 | GPL-3.0 | carrier of P02 and P03; open-code.md, licence warning |
| P33 | Component registry: https://components.espressif.com/components/espressif/bthome (0.1.1), .../jcodybaker/bthome (0.0.5) | 2026-12-29 | Apache-2.0 (file read); MIT (registry entry) | open-code.md |
| P34 | https://github.com/Bluetooth-Devices/bthome-ble commit 59103eda2a49 | 2026-12-29 | MIT (file read) | open-code.md, test oracle |
| P35 | https://github.com/theengs/decoder commit eea5fda6470c | 2026-12-29 | GPL-3.0 (file read) | open-code.md, licence warning |
| P36 | https://github.com/lvgl/lvgl commit 2d4f6d437706, release 9.6.1 | 2026-12-29 | MIT (file read); fonts OFL and others | open-code.md |
| P37 | https://github.com/espressif/esp-bsp commit 850ee485e9b0: esp_lvgl_port, lcd/, lcd_touch/ | 2026-12-29 | Apache-2.0 per component (files read) | open-code.md |
| P38 | https://github.com/espressif/idf-extra-components commit ca529e4ebdc3: pid_ctrl, esp_schedule, network_provisioning, esp_lcd_qemu_rgb, esp_lcd_sim | 2026-12-29 | Apache-2.0 per component (files read) | open-code.md |
| P39 | https://github.com/espressif/esp-protocols commit f1806890de68 (mdns); https://github.com/espressif/esp-mqtt commit a121793a7bad; https://github.com/espressif/esp32-wifi-lib commit 41f5aaaf216b | 2026-12-29 | Apache-2.0 (files read) | open-code.md |
| P40 | https://github.com/lovyan03/LovyanGFX commit 4de2c1a9e0f6 | 2026-12-29 | BSD-2, parts MIT and BSD (file read) | open-code.md |
| P41 | https://github.com/Bodmer/TFT_eSPI commit 16e37595040e | 2026-12-29 | BSD-2, parts MIT and BSD (file read) | open-code.md |
| P42 | https://github.com/moononournation/Arduino_GFX commit e2437e3ba3cb | 2026-12-29 | BSD (file read) | open-code.md |
| P43 | https://github.com/olikraus/u8g2 commit 761f68c0858a | 2026-12-29 | BSD-2, fonts differ (file read) | open-code.md |
| P44 | https://github.com/DaveGamble/cJSON commit 6d9f2443ab07 | 2026-12-29 | MIT (file read) | open-code.md |
| P45 | https://github.com/bblanchon/ArduinoJson commit 08720295f319 | 2026-12-29 | MIT (file read) | open-code.md |
| P46 | https://github.com/ESP32Async/ESPAsyncWebServer commit fa6dcf4fe88d | 2026-12-29 | LGPL-3.0 (file read) | open-code.md, licence warning |
| P47 | https://github.com/hoeken/PsychicHttp commit 418a3285290a | 2026-12-29 | MIT (file read) | open-code.md |
| P48 | https://github.com/tonyp7/esp32-wifi-manager commit ab6ac9a5e908 | 2026-12-29 | MIT (file read) | open-code.md |
| P49 | Component registry search, https://components.espressif.com (captive portal and Wi-Fi setup components) | 2026-12-29 | as stated by the registry, files not read | open-code.md |
| P50 | https://github.com/br3ttb/Arduino-PID-Library commit 524a4268fc01 | 2026-12-29 | MIT, stated in README and source header only | open-code.md |
| P51 | https://github.com/Dlloydev/QuickPID commit c3f64fa24bbd | 2026-12-29 | MIT (file read) | open-code.md |
| P52 | https://github.com/br3ttb/Arduino-PID-AutoTune-Library commit 7c03cf3e7cd4 | 2026-12-29 | BSD, stated in README only | open-code.md |
| P53 | https://github.com/exander77/supertinycron; https://github.com/staticlibs/ccronexpr commit 5d7e772df34a | 2026-12-29 | Apache-2.0 (files read) | open-code.md |
| P54 | https://github.com/nayarsystems/posix_tz_db commit 93447c0ddac3 | 2026-12-29 | MIT, name left as placeholder (file read) | open-code.md |
| P55 | https://github.com/preactjs/preact commit c3867676f183; https://github.com/developit/htm commit d62dcfdc721e; https://github.com/leeoniya/uPlot commit 817eba3069b9 | 2026-12-29 | MIT; Apache-2.0; MIT (files read) | open-code.md |
| P56 | https://github.com/doctest/doctest commit d44d4f6e6623; https://github.com/catchorg/Catch2; https://github.com/ThrowTheSwitch/Unity commit cf021ed54e96 | 2026-12-29 | MIT (file read); Boost 1.0 (GitHub); MIT (file read) | open-code.md |
| P57 | https://github.com/Templarian/MaterialDesign commit 2424e748e0cc; Montserrat, https://github.com/google/fonts/tree/main/ofl/montserrat | 2026-12-29 | Apache-2.0 (file read); OFL 1.1 (file read) | open-code.md |
| P61 | FreeBSD `lib/msun/src/e_powf.c`, https://github.com/freebsd/freebsd-src/blob/e75a1bbc233b/lib/msun/src/e_powf.c (blob 9f670bcd1caa) | 2026-12-29 | SunPro notice of 1993: free to use, copy, modify and distribute if the notice is kept (file read) | **derived code**: `core/src/hybrid_pow.cpp`, which carries the notice |
| P60 | https://github.com/joltwallet/esp_littlefs commit 999328e76f1a; https://github.com/littlefs-project/littlefs commit 6cb4e86540ec | 2026-12-29 | MIT; BSD-3 (files read) | open-code.md |
| P58 | https://github.com/espressif/esp-iot-solution commit 1ca60f6baf49: components/display/lcd/esp_lcd_st7701, esp_lcd_panel_io_additions | 2026-12-29 | Apache-2.0 (files read) | open-code.md, esp-idf.md section 9 |
| P62 | ESP-IDF v5.5.7 (commit 90072eb9) and v5.5.5: Kconfig and linker files of esp_wifi, esp_hw_support, esp_driver_spi, bt; spi_flash_os_func_app.c, flash_mmap.c, cache_utils.c, esp_flash_api.c, core_dump_elf.c, esp_ota_ops.c, bt.c; guides "SPI flash concurrency", "External RAM", "Wi-Fi", "RAM usage"; issues 5923, 18930, 19297, 19461, 19780 of https://github.com/espressif/esp-idf | 2026-12-30 | Apache-2.0; radio libraries closed (sizes and symbol tables only) | radio-code-in-flash.md |

## What matters for the project's licence
- `tools/install/` imports esptool (Espressif, GPL-2.0-or-later) as a library and calls its functions; it does not only start it as a program. The firmware itself does not contain esptool.
- The builder of `tools/install/` had read material of the original as a researcher before; the other builders work from the specs only (`decisions/0001-separate-analysis-and-build.md`). A reader compared tool and guide with the original's page, web flasher and texts: no text and no code of it, only plain facts (partition table, project name, the bytes around the unit's number).
- Licences of everything we ship or build into the images: `third_party/README.md`.
