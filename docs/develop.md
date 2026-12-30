# Develop

Tried in a fresh clone on Ubuntu 26.04 (x86_64). Most work needs no thermostat.

## 1. Set up and run the tests

    sudo apt install git cmake ninja-build g++ python3 python3-venv patch
    git clone https://github.com/DevilRange/open-thermostat3.git
    cd open-thermostat3
    tools/setup.sh pc check
    cmake -S . -B build/pc -G Ninja -DOT3_SCREEN=ON
    cmake --build build/pc
    ctest --test-dir build/pc -j 4 --output-on-failure

Clone it with git: the build takes its version from there. `setup.sh` downloads into the folder `.toolchain/` of the clone and changes nothing else on your computer. With 4 processor cores the build takes about 4 minutes and the tests up to 2.

[development.md](development.md) has the details: versions, sizes, what each test runs, and how to build a released version again.

## 2. The web page

    python3 tools/web/mock_thermostat.py firmware/web

Then open http://127.0.0.1:8080. A simulated thermostat answers the page, and `--scenario heating` shows it with the burner on. The page is plain HTML and JavaScript without a build step.

## 3. Build the firmware

    tools/setup.sh firmware
    firmware/build.sh house

The first command fetches ESP-IDF 5.5.7 and two libraries (0.3 GB, 1.5 GB on the disk). The build takes about 2 minutes. The result is `firmware/build/house/open_thermostat3.bin`.

## 4. Put it on your thermostat

Commit first: the version is the commit, and the installation tool refuses a build from changed files. If Open Thermostat 3 is running already, use its page: Menu, Firmware update, "Install from a file". Otherwise follow [the guide for switching](switch.md) with the tool in `tools/install`. Keep the backup of the original at hand.

## 5. Where things are

| Folder | What |
|---|---|
| `core/` | heating control, schedule, settings, OpenTherm and MQTT messages. Portable C++20, runs on a PC |
| `firmware/components/app` | start, tasks and main loop on the ESP32-S3 |
| `firmware/components/board`, `bluetooth`, `network`, `update` | drivers, thermometers, Wi-Fi with web server and MQTT, updates |
| `firmware/components/screen` | the pages of the touchscreen (LVGL) |
| `firmware/web` | the web page |
| `specs/` | how the original behaves; `specs/vectors/` holds recordings of it |
| `tests/unit`, `parity`, `system`, `device` | single functions, comparison with the recordings, simulated houses, the whole program with simulated hardware |
| `tools/install` | the tool for the first installation |

[architecture.md](architecture.md) shows how the parts work together. [coding-standard.md](coding-standard.md) has the rules that the checks enforce.

## 6. Add a setting

1. Add it at the end of both lists in `core/include/ot3/settings_table.h`. The name has at most 15 characters, and the default has to behave like the original. Settings after the original's are stored in an area of their own.
2. Give it a range in `core/src/settings_checks.cpp`.
3. Let the page and MQTT write it in `core/src/settings_config.cpp`, and read it in `firmware/components/network/requests/config_answers.cpp`.
4. Hand it to the control in `core/include/ot3/control_settings.h` and `firmware/components/app/src/settings_mapping.cpp`.
5. Put the field on its page in `firmware/web/js/pages/`, its texts into `texts-fields.js`, and its default into `tools/web/mock_scenarios.py` and `mock_state.py`.
6. If something ends when the user goes back to the original, say so in `firmware/web/js/way-back.js`.
7. Add tests in `tests/unit/`, and the setting to the two lists `OWN` and `OWN_AT_FIRST` in `tools/hw/moving.py`.

## 7. Before you change something

- The original has to work again after going back. Never store anything new in the area `nvs`: it is nearly full, and it belongs to the original.
- The partition table is fixed, because an update can't change it. The update record (`core/include/ot3/update/update_record.h`) may only grow at its end.
- Internal memory is scarce, flash and PSRAM are not. The limits are in [resource-budget.md](resource-budget.md).
- `core/` never allocates memory and knows nothing of ESP-IDF.
- Compare times with `ot3/elapsed.h` only. The millisecond counter starts again after 49.7 days.
- The link to the boiler starts before the radio, and nothing may delay it.
- Hardware code that looks odd (a wait, a pin set twice) mostly follows what the original does on this board. Look into [hardware-connections.md](hardware-connections.md) first.
- A corrected fault of the original has a switch in the tests. With all switches off, the control has to equal the recordings bit for bit.
- The web page may have 130 KB when packed.

## 8. Send a change, or fork

Run the tests, and `tools/check/check.sh format rules web install`. The step `web` needs node 22 or newer. In the pull request, say what you tried on a real thermostat and what only on a computer. You may use AI; say so, and read what it wrote.

I can't promise to look at every change. The [MIT licence](../LICENSE) lets you go your own way. If you publish your fork, give it a name of its own.
