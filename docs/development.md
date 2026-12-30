# Development: set up, test, build
Commands for a fresh clone on Linux. Tried on Ubuntu 26.04 (x86_64, g++ 15.2, cmake 4.2, Python 3.14) with an empty home folder. No other system has been tried. The times were measured with 4 processor cores. Sections 3 to 5 take about 15 minutes and 3.5 GB.

## 1. Get the code
    git clone https://github.com/DevilRange/open-thermostat3.git
    cd open-thermostat3

A clone, not an archive: the build takes its version from git. All commands below are for this folder.

## 2. System packages
Debian and Ubuntu:

    sudo apt install git cmake ninja-build g++ python3 python3-venv patch

Needed are cmake 3.22, g++ 13 and Python 3.11 or newer (Python 3.14 at most). `tools/setup.sh` names what is missing and installs no system packages itself.

## 3. Set up
    tools/setup.sh pc firmware check

| Part | What for | Download | On the disk | Time |
|---|---|---|---|---|
| `pc` | tests on the computer; looks for the system packages only | nothing | nothing | |
| `firmware` | ESP-IDF 5.5.7, its compiler, its Python packages, mdns, LovyanGFX | 0.3 GB | 1.5 GB | 2 min |
| `check` | clang-format, clang-tidy, cppcheck, gcovr | 0.06 GB | 0.2 GB | 10 s |
| `emulator` | Espressif's emulator and debugger for the ESP32-S3; includes `firmware` | 0.06 GB more | 0.3 GB more | |

Each part can also be set up alone, or later. Everything goes into `.toolchain/` in the clone, in fixed versions, from github.com, pypi.org and components.espressif.com. The versions are checked by commit or
checksum. Nothing is written outside the clone. A second call fetches only what is missing. To undo it, delete `.toolchain/`.

## 4. Tests on the computer
    cmake -S . -B build/pc -G Ninja -DOT3_SCREEN=ON
    cmake --build build/pc
    ctest --test-dir build/pc -j 4 --output-on-failure

They need only the part `pc`. 5 minutes for the build, 1 to 2 for the tests, 1 GB in `build/pc/`.

| Test | What it runs |
|---|---|
| `unit_tests` | the thermostat logic (`core/`) against the specifications |
| `parity_*` | the same logic against recorded behaviour of the original (`specs/vectors/`) |
| `system_tests` | the logic with a simulated house and boiler |
| `network_tests`, `update_request_tests` | requests of the web page, Wi-Fi, MQTT |
| `update_tests` | the update from a file and the storage of the settings on ESP-IDF's own code; only with the part `firmware` |
| `screen_tests`, `screen_states`, `device_trace`, `device_tests` | the pages of the screen and the device application on simulated hardware; only with `-DOT3_SCREEN=ON` |

The default build type is RelWithDebInfo; for a debugger add `-DCMAKE_BUILD_TYPE=Debug`, with which the tests take several times as long. `tools/check/check.sh gcc` runs the same tests with checks for wrong memory access and undefined behaviour: 11 minutes, 2 GB in
`build/check/`, last line `GATE PASSED (gcc)`.

## 5. Build the firmware
    firmware/build.sh house

Result: `firmware/build/house/open_thermostat3.bin`, the image for a thermostat. 2 minutes, 0.4 GB. The compiler's output is in `firmware/build/house.log`. The version of the image is the commit, with `-dirty` if files
are changed. The build ends with an error if an option is not the wanted one or a size limit is broken. How to put the image on a thermostat: `docs/switch.md`.

## 6. Build a released version again
    git checkout 1.0.0
    firmware/build.sh house --release
    sha256sum releases/1.0.0/open_thermostat3.bin
    git switch -

The same commit gives the same image, byte for byte, also in another folder. So the checksum has to be that of the image on the release page. `--release` works on a commit with a version tag, without changed files, and once per
version: to repeat it, delete `releases/1.0.0/` first.

## 7. Quick check before a commit
    tools/check/check.sh format rules

Layout of the code and those rules of `docs/coding-standard.md` that a script can check; a few seconds. Needs the part `check`. More steps:

| Step | Checks | Needs |
|---|---|---|
| `web` | the web page | node 22 or newer |
| `install` | the tool for the first installation | |
| `cppcheck`, `tidy` | static analysis | part `check`, for `tidy` also clang |
| `clang` | the tests of section 4 with clang | clang |

`tools/check/check.sh` without a step runs the full gate. Its step `esp32` also needs ESP-IDF 5.5.5, which `tools/setup.sh` does not fetch, so the full gate fails with the tools from section 3.
