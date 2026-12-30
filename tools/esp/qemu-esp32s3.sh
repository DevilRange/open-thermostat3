#!/usr/bin/env bash
# Starts Espressif's emulator for the ESP32-S3 from .toolchain/esp (tools/setup.sh emulator). Usage: tools/esp/qemu-esp32s3.sh [options of qemu-system-xtensa]
# The emulator needs libslirp.so.0 (Debian and Ubuntu: libslirp0). A copy in .toolchain/esp/extra-lib is taken instead, if there is one, for this one program only.
set -eu
root=$(git -C "$(dirname "$0")" rev-parse --path-format=absolute --git-common-dir); esp=${OT3_ESP_TOOLS:-$(dirname "$root")/.toolchain/esp}
qemu=$(echo "$esp"/tools/tools/qemu-xtensa/*/qemu/bin/qemu-system-xtensa)
[ -x "$qemu" ] || { echo "emulator not found in $esp" >&2; exit 2; }
LD_LIBRARY_PATH="$esp/extra-lib" exec "$qemu" -machine esp32s3 "$@"
