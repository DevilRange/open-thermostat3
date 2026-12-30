#!/usr/bin/env bash
# The device image in the emulator against a real Home Assistant, see README.md. Needs firmware/build.sh emulator and the set-up of README.md.
# Usage: tools/run/heavy.sh tests/homeassistant/whole_unit.sh [schedule | exhaust | burner | pushes MINUTES]. OT3_PATIENCE=4: longer time limits for a computer under load.
# Everything runs in a box, as in run.sh: no network but its own 127.0.0.1, nothing of the home folder but the tools, two folders to write to.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
common=$(git -C "$root" rev-parse --path-format=absolute --git-common-dir)
toolchain=$(dirname "$common")/.toolchain
tools=${OT3_HA_TOOLS:-$toolchain/homeassistant}
work=$root/build/whole_unit
[ -x "$tools/venv/bin/hass" ] || { echo "Home Assistant is missing: README.md, Set-up"; exit 2; }
[ -f "$root/firmware/build/emulator/open_thermostat3_emulator.elf" ] || { echo "the image is missing: firmware/build.sh emulator"; exit 2; }
gdb=$(echo "$toolchain"/esp/tools/tools/xtensa-esp-elf-gdb/*/xtensa-esp-elf-gdb/bin/xtensa-esp32s3-elf-gdb)
rm -rf "${work:?}"
mkdir -p "$work/home"
exec nice -n 10 bwrap --ro-bind / / --dev /dev --proc /proc --tmpfs /run --tmpfs /tmp --tmpfs "$HOME" \
    --ro-bind "$common" "$common" --ro-bind "$toolchain/esp" "$toolchain/esp" --ro-bind "$tools" "$tools" --ro-bind "$root" "$root" \
    --bind "$root/firmware/build" "$root/firmware/build" --bind "$work" "$work" \
    --unshare-net --unshare-pid --unshare-ipc --die-with-parent --new-session --chdir "$work" --clearenv \
    --setenv PATH "$tools/venv/bin:/usr/bin:/usr/sbin" --setenv HOME "$work/home" --setenv LANG C.UTF-8 --setenv PYTHONDONTWRITEBYTECODE 1 \
    --setenv OT3_HA_TOOLS "$tools" --setenv OT3_HA_WORK "$work" --setenv OT3_HA_PROGRAM none --setenv OT3_GDB "$gdb" \
    --setenv OT3_PATIENCE "${OT3_PATIENCE:-2}" --setenv OT3_UNIT_SECONDS "${OT3_UNIT_SECONDS:-3000}" \
    "$tools/venv/bin/python" "$here/whole_unit.py" "$@"
