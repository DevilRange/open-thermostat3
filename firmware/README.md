# Device firmware

The ESP-IDF application for the thermostat (ESP32-S3). How to build it and run it in the emulator: `docs/develop.md`.

| Folder | Content |
|---|---|
| `main` | `app_main()` |
| `components/app` | start order, tasks, main loop |
| `components/display` | LVGL on panel and touch, dimming |
| `components/board` | drivers: panel, backlight, touch, I2C, temperature sensor, UART to the STM32 |
| `components/screen` | the pages; know nothing of the device |
| `components/core`, `components/lvgl` | build files for `core/` and `third_party/lvgl` |

The PC builds the same files with a simulated ESP-IDF in `tests/device/`.
